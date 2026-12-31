// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/work.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <random>
#include <span>
#include <system_error>

#include "file_words.hpp"
#include "json_parts.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "openmoo2/editor/plain_words.hpp"
#include "own_text.hpp"

namespace openmoo2::editor {
namespace {

constexpr int kSaveAfter = 1000;       // milliseconds without a change
constexpr int kFirstSaveAfter = 3000;  // the folder gets the name of the campaign: its title is typed to the end first
constexpr int kTryAgain = 5000;        // after a fault
constexpr int kSearch = 12;            // galaxies looked at for a fair one
constexpr std::size_t kKeptGalaxies = 256;  // more than a campaign can have maps
constexpr int kFirstRace = 5, kFirstRival = 10, kRaces = 13;
constexpr std::uint32_t kNextSeeds = 1009;  // from the seed of one map to where the search for the next one begins

// What decides about the galaxy: the size, the seed and the races in their order.
std::string galaxy_mark(const Plan& plan) {
    std::string out = std::format("{} {} {}", plan.seed, plan.size, plan.race);
    for (const Rival& r : plan.rivals) {
        out += std::format(" {}", r.race);
    }
    return out;
}

// What a campaign says about its rules, as Work::Look gets it. What the player may choose is asked at the start and
// left out.
std::string rules_of(const Document& document) {
    const JsonValue* rules = document.find({std::string{parts::kMain}, std::string{"rules"}});
    if (rules == nullptr || !rules->is_object()) {
        return {};
    }
    JsonValue out = *rules;
    std::erase_if(out.members, [](const JsonMember& m) { return m.key != "preset" && m.key != "options"; });
    const JsonValue* options = out.find("options");
    const bool usual = parts::text_in(out, "preset") != "none" && (options == nullptr || options->items.empty());
    return usual ? std::string{} : write_json(out);
}

// Where campaign.json names the text with the name of a place; the member may be missing yet. Empty = no such place.
Path rule_place_name(const Document& document, std::string_view station, std::string_view place) {
    const JsonValue* nodes = document.find({std::string{parts::kMain}, std::string{parts::kStations}});
    const std::size_t node = nodes != nullptr ? parts::index_of(nodes->items, station) : parts::kNoIndex;
    if (node == parts::kNoIndex) {
        return {};
    }
    const std::size_t at = parts::index_of(parts::list_in(nodes->items[node], "places"), place);
    return at == parts::kNoIndex
               ? Path{}
               : Path{std::string{parts::kMain}, std::string{parts::kStations}, node, std::string{"places"}, at,
                      std::string{"name"}};
}

}  // namespace

std::filesystem::path work_folder(const std::filesystem::path& campaigns) {
    return campaigns / "work";
}
std::filesystem::path copies_folder(const std::filesystem::path& campaigns) {
    return campaigns / "copies";
}
std::filesystem::path tables_folder(const std::filesystem::path& campaigns) {
    return campaigns / "tables";
}

// ---- opening ----

Expected<GalaxyFacts, Words> Work::fair_plan(Plan& plan, const Look& look, const std::string& rules) {
    GalaxyFacts facts;
    const std::uint32_t seed = plan.seed;
    for (int n = 0; n < kSearch; ++n) {
        plan.seed = seed + static_cast<std::uint32_t>(n);
        auto made = look(plan, rules);
        if (!made) {
            return made;
        }
        facts = std::move(*made);
        if (fair_galaxy(facts)) {
            break;
        }
    }
    plan.fingerprint = facts.fingerprint;
    return facts;
}

Expected<std::unique_ptr<Work>, Words> Work::begin(std::string_view language, std::filesystem::path campaigns,
                                                   std::uint32_t seed, Look look) {
    Plan plan;
    plan.language = language;
    plan.title = own_title(language);
    plan.race = kFirstRace;
    plan.rivals.push_back({.id = "rival", .race = kFirstRival});
    plan.seed = seed;
    auto facts = fair_plan(plan, look, {});
    if (!facts) {
        return Unexpected<Words>{facts.error()};
    }
    if (auto first = new_task(Card::hold, plan, *facts, language == "de")) {
        plan.tasks.push_back(std::move(*first));
    }
    plan.begin = own_begin(plan);
    plan.end = own_end(plan);
    // The time and a number drawn by lot make the id: nobody sees it, and two campaigns never have the same, also when
    // two programs make them in the same second.
    std::string id = std::format("own.{}-{:08x}", now().text(), std::random_device{}());
    std::ranges::replace_if(id, [](char c) { return c == ' ' || c == ':'; }, '-');
    auto document = new_document(plan, id);
    if (!document) {
        return Unexpected<Words>{document.error()};
    }
    std::unique_ptr<Work> out{new Work(std::move(*document), std::move(campaigns), std::move(look))};
    out->facts_ = std::move(*facts);
    out->facts_of_ = out->mark_of(plan);
    out->made_.emplace_back(out->facts_of_, out->facts_);
    out->renew();
    if (!out->has_map_) {
        return Unexpected<Words>{{"The new campaign has another shape than the guide expects.",
                                  "Die neue Kampagne hat eine andere Form, als der Assistent erwartet."}};
    }
    OPENMOO2_LOG_INFO("editor", "a new campaign, seed {}", plan.seed);
    return out;
}

Expected<std::unique_ptr<Work>, Words> Work::open(const std::filesystem::path& folder, std::filesystem::path campaigns,
                                                  Look look) {
    auto opened = Storage::open(folder, copies_folder(campaigns) / folder.filename());
    if (!opened) {
        const campaign::Problem& first = opened.error().front();
        return Unexpected<Words>{{plain_words(first, false), plain_words(first, true)}};
    }
    const JsonValue* stations = opened->document.find({std::string{parts::kMain}, std::string{parts::kStations}});
    if (stations != nullptr && stations->items.size() > campaign::kMaxStations) {
        return Unexpected<Words>{{std::format("This campaign has {} stations; at most {} are possible.",
                                              stations->items.size(), campaign::kMaxStations),
                                  std::format("Diese Kampagne hat {} Stationen; höchstens {} sind möglich.",
                                              stations->items.size(), campaign::kMaxStations)}};
    }
    std::unique_ptr<Work> out{new Work(std::move(opened->document), std::move(campaigns), std::move(look))};
    out->storage_.emplace(std::move(opened->storage));
    out->lamp_ = Lamp::saved;
    out->renew();
    OPENMOO2_LOG_INFO("editor", "opened {}", log::path_str(folder));
    return out;
}

// ---- changing ----

Expected<GalaxyFacts, Words> Work::galaxy_of(const Plan& plan) {
    const std::string mark = mark_of(plan);
    if (const auto found = std::ranges::find(made_, mark, &std::pair<std::string, GalaxyFacts>::first);
        found != made_.end()) {
        return found->second;
    }
    auto facts = look_(plan, rules_);
    if (facts) {
        if (made_.size() >= kKeptGalaxies) {
            made_.erase(made_.begin());
        }
        made_.emplace_back(mark, *facts);
    }
    return facts;
}

std::string Work::mark_of(const Plan& plan) const {
    return galaxy_mark(plan) + rules_;
}

const GalaxyFacts* Work::known_galaxy(const Plan& plan) const {
    const auto found = std::ranges::find(made_, mark_of(plan), &std::pair<std::string, GalaxyFacts>::first);
    return found != made_.end() ? &found->second : nullptr;
}

void Work::renew() {
    chart_ = read_chart(document_);
    rules_ = rules_of(document_);
    ++version_;
    plans_.clear();
    for (const ChartStation& s : chart_.stations) {
        if (s.kind == StationKind::map && !s.by_hand) {
            plans_.push_back(std::move(*read_plan(document_, s.id)));
        }
    }
    // The map that was worked on, else the first one the guide can show.
    const auto same = std::ranges::find(plans_, map_, &Plan::map);
    has_map_ = !plans_.empty();
    if (has_map_) {
        Plan plan = same != plans_.end() ? *same : plans_.front();
        map_ = plan.map;
        if (const std::string mark = mark_of(plan); mark != facts_of_ || facts_.stars.empty()) {
            facts_of_ = mark;
            if (auto facts = galaxy_of(plan)) {
                facts_ = std::move(*facts);
            } else {
                facts_ = {};  // the pages show an empty sky, and whatever is wrong can still be changed
                OPENMOO2_LOG_WARN("editor", "no galaxy: {}", facts.error().en);
            }
        }
        plan_ = std::move(plan);
    } else {
        plan_ = Plan{.map = {}};
        const JsonValue* package = document_.find({std::string{parts::kMain}, std::string{"package"}});
        plan_.language = package != nullptr ? parts::text_in(*package, "default_language") : plan_.language;
        const JsonValue* title = document_.find(title_path(document_));
        plan_.title = title != nullptr && title->is_string() ? title->string : std::string{};
    }
    judge();
}

bool Work::show_map(std::string_view station) {
    if (plan_of(station) == nullptr) {
        return false;
    }
    if (map_ != station) {
        finish_typing();
        map_ = station;
        renew();
    }
    return true;
}

const Plan* Work::plan_of(std::string_view station) const noexcept {
    const auto at = std::ranges::find(plans_, station, &Plan::map);
    return at != plans_.end() ? &*at : nullptr;
}

bool Work::changes_planets_at_start(std::string_view station) const {
    const JsonValue* nodes = document_.find({std::string{parts::kMain}, std::string{parts::kStations}});
    if (nodes == nullptr) {
        return false;
    }
    const std::size_t at = parts::index_of(nodes->items, station);
    return at != parts::kNoIndex &&
           std::ranges::any_of(parts::list_in(nodes->items[at], "at_start"),
                               [](const JsonValue& e) { return parts::text_in(e, "do") == "change_planet"; });
}

const GalaxyFacts* Work::galaxy_of_map(std::string_view station) const {
    const Plan* plan = plan_of(station);
    return plan != nullptr ? known_galaxy(*plan) : nullptr;
}

bool Work::guide_shows_all() const noexcept {
    return guide_fits() && chart_.stations.size() <= 2;
}

bool Work::look_at_next_map() {
    for (const Plan& plan : plans_) {
        const std::string mark = mark_of(plan);
        if (known_galaxy(plan) != nullptr || no_galaxy_.contains(mark)) {
            continue;
        }
        if (const auto facts = galaxy_of(plan); !facts) {
            OPENMOO2_LOG_WARN("editor", "no galaxy for {}: {}", log::untrusted(plan.map), facts.error().en);
            no_galaxy_.insert(mark);
        }
        judge();
        return true;
    }
    return false;
}

// The guide's own checks know a repair, so they go first; what the game itself refuses stops the start in any case.
void Work::judge() {
    const std::vector<Finding> found = document_.check(&untold_);
    more_behind_ = std::ranges::any_of(found, [](const Finding& f) {
        using campaign::Fault;
        const campaign::Problem& p = f.problem;
        const bool unread = p.fault == Fault::none || p.fault == Fault::text_too_long ||
                            p.fault == Fault::file_too_large || p.fault == Fault::language_missing;
        return !p.warning && (p.file == parts::kMain || (p.file.starts_with("text/") && unread));
    });
    points_ = points_of(
        document_, chart_, found, plans_, [this](const Plan& p) { return known_galaxy(p); },
        naming_ ? std::string_view{map_} : std::string_view{});
    advice_ = has_map_ && !facts_.stars.empty() ? advice_for(plan_, facts_) : Advice{};
    if (advice_.kind == Advice::Kind::stop) {
        return;
    }
    const auto tell = [&](Advice::Kind kind) {
        const auto first = std::ranges::find(points_, kind, &Point::kind);
        if (first != points_.end()) {
            advice_ = {.kind = kind, .text = first->text};
            if (first->plan && first->station == map_) {  // the pages of the guide repair their own map
                advice_.repaired = first->plan;
                advice_.button = first->button;
            }
        }
        return first != points_.end();
    };
    if (!tell(Advice::Kind::stop) && advice_.kind == Advice::Kind::fine) {
        (void)tell(Advice::Kind::look);
    }
}

void Work::changed() {
    waited_ = 0;
    rescued_ = false;
    if (lamp_ != Lamp::outside) {
        lamp_ = Lamp::saving;
    }
}

Words Work::set_field(std::string step, const Task& value, FieldKind field) {
    leave_rules();
    // The step before is taken back when it was about the same field, so this one leads from where it began.
    if (same_field_ == std::pair{value.id, field} && document_.undo()) {
        renew();
        changed();  // the files hold the value before, also when nothing is different in the end
    }
    Plan to = plan_;
    const auto task = std::ranges::find(to.tasks, value.id, &Task::id);
    if (task == to.tasks.end()) {
        return {"There is no such goal.", "Dieses Ziel gibt es nicht."};
    }
    switch (field) {
        case FieldKind::must:
            task->must = value.must;
            break;
        case FieldKind::count:
            task->count = value.count;
            break;
        case FieldKind::hold:
            task->hold = value.hold;
            break;
        case FieldKind::until:
            task->until = value.until;
            break;
        case FieldKind::star:
            task->star = value.star;
            break;
        case FieldKind::rival:
            task->rival = value.rival;
            break;
        case FieldKind::treaty:
            task->treaty = value.treaty;
            break;
        case FieldKind::none:
            return {};
    }
    const std::size_t steps = document_.steps();
    Words fault = change(std::move(step), std::move(to));
    // Back at the value it had at first: there is no step to go on with.
    same_field_ = fault.empty() && document_.steps() > steps ? std::pair{value.id, field}
                                                             : std::pair{std::string{}, FieldKind::none};
    return fault;
}

// Another people of the player changes the galaxies of all maps, and an opponent cannot have it, too.
Expected<std::vector<Command>, Words> Work::commands_for(const Plan& to) {
    auto out = plan_changes(document_, to);
    if (!out || to.race == plan_.race) {
        return out;
    }
    // One made by hand would keep the galaxy of the old people, and the game would refuse it.
    for (const ChartStation& s : chart_.stations) {
        const JsonValue* galaxy = s.kind == StationKind::map && s.by_hand
                                      ? document_.find({std::string{parts::kMain}, std::string{parts::kStations},
                                                        s.node, std::string{"galaxy"}})
                                      : nullptr;
        if (galaxy != nullptr && !parts::text_in(*galaxy, "fingerprint").empty()) {
            return Unexpected<Words>{
                Words{std::format("The map \"{}\" was made by hand and fits this race only. Change it in the files "
                                  "of the campaign.",
                                  s.title),
                      std::format("Die Karte \"{}\" wurde von Hand gemacht und gilt nur für dieses Volk. Ändere es in "
                                  "den Dateien der Kampagne.",
                                  s.title)}};
        }
    }
    for (const Plan& before : plans_) {
        if (before.map == to.map) {
            continue;
        }
        Plan other = before;
        other.race = to.race;
        for (Rival& r : other.rivals) {
            r.race = r.race == to.race ? plan_.race : r.race;
        }
        const auto was = galaxy_of(before), now = galaxy_of(other);
        if (!was || !now) {
            return Unexpected<Words>{!was ? was.error() : now.error()};
        }
        other.fingerprint = now->fingerprint;
        const auto more = plan_changes(document_, fitted(before, std::move(other), *was, *now));
        if (!more) {
            return more;
        }
        out->insert(out->end(), more->begin(), more->end());
    }
    return out;
}

Words Work::change(std::string step, Plan to) {
    leave_rules();
    same_field_ = {};
    document_.finish_typing();
    own_words_ = {};
    if (!has_map_) {
        return {"There is no map.", "Es gibt keine Karte."};
    }
    GalaxyFacts facts = facts_;
    if (mark_of(to) != mark_of(plan_)) {
        auto other = galaxy_of(to);
        if (!other) {
            return other.error();
        }
        facts = std::move(*other);
        to.fingerprint = facts.fingerprint;
    }
    to = fitted(plan_, std::move(to), facts_, facts);
    if (to.begin == plan_.begin && plan_.begin == own_begin(plan_)) {
        to.begin = own_begin(to);
    }
    if (to.ends && to.end == plan_.end && plan_.end == own_end(plan_)) {
        to.end = own_end(to);
    }
    const std::size_t steps = document_.steps();
    auto commands = commands_for(to);
    if (commands && to.rivals.size() < plan_.rivals.size()) {
        if (const auto named = still_named(*commands)) {
            return *named;
        }
    }
    const auto done = !commands           ? ChangeResult{Unexpected<Words>{commands.error()}}
                      : commands->empty() ? ChangeResult{std::monostate{}}
                                          : document_.change(std::move(step), std::move(*commands));
    if (!done) {
        OPENMOO2_LOG_WARN("editor", "refused: {}", done.error().en);
        return done.error();
    }
    if (document_.steps() == steps && plan_ == to) {
        return {};  // nothing was different
    }
    facts_ = std::move(facts);
    facts_of_ = mark_of(to);
    renew();
    changed();
    return {};
}

Words Work::type(Text text, std::string step, const std::string& words, std::string_view place) {
    leave_rules();
    same_field_ = {};
    OwnText own;
    if (text == Text::title) {
        own.at = title_path(document_);  // a map without a name of its own shares it
        // A star that shares it, too, has far less room: the title gets a text of its own then.
        if (!own.at.empty() && names_a_star(document_, std::get<std::string>(own.at.back()))) {
            own = own_text(document_, {std::string{parts::kMain}, std::string{"package"}, std::string{"title"}});
        }
    } else {
        own = own_text(document_, text == Text::begin ? begin_named(document_, plan_.map)
                                  : text == Text::end ? end_named(document_, plan_.map)
                                                      : name_named(document_, place, plan_.map));
    }
    if (own.at.empty()) {
        return {"There is no such text.", "Diesen Text gibt es nicht."};
    }
    if (const auto done = document_.type(std::move(step), std::move(own.at), text_value(words), std::move(own.before));
        !done) {
        return done.error();
    }
    naming_ = text == Text::place;
    words_typed_ = words_typed_ || text == Text::begin || text == Text::end;
    own_words_ = {};
    renew();
    changed();
    return {};
}

void Work::finish_typing() {
    same_field_ = {};
    leave_rules();
    // Blanks at the ends of a star's name are no part of it; taking them off belongs to the typing.
    if (std::exchange(naming_, false)) {
        for (const Task& t : std::vector<Task>{plan_.tasks}) {
            if (const std::string name = trimmed(t.name); t.card == Card::settle && !name.empty() && name != t.name) {
                OwnText own = own_text(document_, name_named(document_, t.place, plan_.map));
                (void)document_.type("the name of a star", own.at, text_value(name), std::move(own.before));
                changed();
            }
        }
        renew();
    }
    finish_texts();
    document_.finish_typing();
    // Only what was typed here is filled: whoever looks at a campaign must not change it. A text that is missing or
    // stands under another name in a file by hand is told instead (chart_check.hpp).
    if (!std::exchange(words_typed_, false) || !has_map_ ||
        (!plan_.begin.empty() && (!plan_.ends || !plan_.end.empty()))) {
        return;
    }
    const bool german = plan_.language == "de";
    Plan filled = plan_;
    filled.begin = plan_.begin.empty() ? own_begin(plan_) : plan_.begin;
    filled.end = plan_.ends && plan_.end.empty() ? own_end(plan_) : plan_.end;
    (void)change(german ? "Text des Programms" : "text of the program", std::move(filled));
}

void Work::finish_texts() {
    // A text of the chart that was left empty gets the program's words, in the same step.
    if (const auto [at, own] = std::exchange(own_words_, {}); !at.empty()) {
        const JsonValue* now = document_.find(at);
        if (now != nullptr && now->is_string() && trimmed(now->string).empty()) {
            (void)document_.type("words of the program", at, text_value(plan_.language == "de" ? own.de : own.en));
            renew();
            changed();
        }
    }
    // A translation that was left empty is none: the player reads the main language.
    if (const Path at = std::exchange(translated_, {}); !at.empty()) {
        const JsonValue* now = document_.find(at);
        const bool there = now != nullptr && now->is_string();
        const std::string words = there ? trimmed(now->string) : std::string{};
        bool other = false;
        if (there && words.empty()) {
            other = document_.join({erase_value(at)});
        } else if (there && words != now->string && names_a_star(document_, std::get<std::string>(at.back()))) {
            // Blanks at the ends of a star's name are no part of it, as in the main language.
            other = document_.type("the name of a star", at, text_value(words)).has_value();
        }
        if (other) {
            renew();
            changed();
        }
    }
}

Words Work::another_galaxy(std::string step, std::uint32_t seed) {
    const std::uint32_t left = plan_.seed;
    Plan to = plan_;
    to.seed = seed;
    Words fault = change(std::move(step), std::move(to));
    if (fault.empty() && left != seed) {
        seeds_.emplace_back(plan_.map, left);
    }
    return fault;
}

bool Work::has_galaxy_before() const noexcept {
    return std::ranges::find(seeds_, plan_.map, &std::pair<std::string, std::uint32_t>::first) != seeds_.end();
}

Words Work::galaxy_before(std::string step) {
    const auto last =
        std::ranges::find(seeds_.rbegin(), seeds_.rend(), plan_.map, &std::pair<std::string, std::uint32_t>::first);
    if (last == seeds_.rend()) {
        return {};
    }
    Plan to = plan_;
    to.seed = last->second;
    Words fault = change(std::move(step), std::move(to));
    if (fault.empty()) {
        seeds_.erase(std::next(last).base());
    }
    return fault;
}

// ---- the chart ----

Work::Did Work::done(ChartResult change, std::string step) {
    leave_rules();
    if (!change) {
        return {.fault = change.error()};
    }
    if (change->commands.empty()) {
        return {.station = change->chosen};
    }
    if (const auto changed_now = document_.change(std::move(step), std::move(change->commands)); !changed_now) {
        OPENMOO2_LOG_WARN("editor", "refused: {}", changed_now.error().en);
        return {.fault = changed_now.error()};
    }
    renew();
    changed();
    return {.station = change->chosen};
}

Work::Did Work::change_chart(std::string step, const std::function<ChartResult(const ChartEdit&)>& make) {
    finish_typing();
    return done(make(ChartEdit{document_, chart_}), std::move(step));
}

// A campaign with a new map: the people of the player, and an opponent the maps before did not have.
Expected<Document, Words> Work::new_map(Card card) {
    const JsonValue* player = document_.find({std::string{parts::kMain}, std::string{"player"}, std::string{"race"}});
    const bool german = plan_.language == "de";
    if (player == nullptr || !player->is_integer()) {
        return Unexpected<Words>{
            {"Who plays was made by hand in this campaign. A new map cannot be made here.",
             "Wer spielt, wurde in dieser Kampagne von Hand gemacht. Eine neue Karte lässt sich hier nicht anlegen."}};
    }
    Plan plan;
    plan.language = plan_.language;
    plan.title = "-";
    plan.race = static_cast<int>(player->integer);
    std::set<int> seen{plan.race};
    std::uint32_t seed = plan_.seed;
    for (const Plan& p : plans_) {
        seed = std::max(seed, p.seed);
        for (const Rival& r : p.rivals) {
            seen.insert(r.race);
        }
    }
    int race = kFirstRival;
    for (int n = 0; n < kRaces && (race == plan.race || (seen.contains(race) && n + 1 < kRaces)); ++n) {
        race = (race + 1) % kRaces;
    }
    race = race == plan.race ? (race + 1) % kRaces : race;
    plan.rivals.push_back({.id = "rival", .race = race});
    plan.seed = seed + kNextSeeds;
    auto facts = fair_plan(plan, look_, rules_);
    if (!facts) {
        return Unexpected<Words>{facts.error()};
    }
    auto task = new_task(card, plan, *facts, german);
    task = task ? std::move(task) : new_task(Card::hold, plan, *facts, german);
    if (task) {
        plan.tasks.push_back(std::move(*task));
    }
    plan.begin = own_begin(plan);
    made_.emplace_back(mark_of(plan), std::move(*facts));
    return new_document(plan);
}

Work::Did Work::add_station(std::string step, StationKind kind, const WayRef& way, std::optional<Cell> cell) {
    finish_typing();
    std::optional<Document> map;
    if (kind == StationKind::map) {
        auto made = new_map(Card::hold);
        if (!made) {
            return {.fault = made.error()};
        }
        map = std::move(*made);
    }
    return done(ChartEdit{document_, chart_}.add(kind, way, cell, map ? &*map : nullptr), std::move(step));
}

Work::Did Work::add_station(std::string step, StationKind kind, std::string_view station) {
    finish_typing();
    const ChartEdit edit{document_, chart_};
    if (const ChartStation* s = chart_.find(station); s == nullptr || !s->ways.empty()) {
        const auto way = edit.way_for(kind, station);
        return way ? add_station(std::move(step), kind, *way) : Did{.fault = way.error()};
    }
    if (kind != StationKind::map) {
        return done(edit.add_before(kind, station), std::move(step));
    }
    const auto map = new_map(Card::hold);
    return map ? done(edit.add_before(kind, station, &*map), std::move(step)) : Did{.fault = map.error()};
}

Work::Did Work::tell_story(std::string step, Story story) {
    finish_typing();
    auto made = make_story(document_, story, has_map_ ? plans_.front().map : std::string{}, [&](Card card) {
        auto map = new_map(card);
        // The next one of the same story has another opponent and another galaxy.
        if (map) {
            if (auto plan = read_plan(*map)) {
                plans_.push_back(std::move(*plan));
            }
        }
        return map;
    });
    if (!made) {
        renew();
        return {.fault = made.error()};
    }
    if (const auto taken = document_.take(std::move(step), made->files()); !taken) {
        renew();
        return {.fault = taken.error()};
    }
    renew();
    changed();
    return {.station = chart_.start.empty() ? std::string{} : chart_.start.back().to};
}

// ---- goals and events ----

// Whatever else is done: the next step on a goal or an event is one of its own, and a name that was typed is finished.
void Work::leave_rules() {
    same_rule_.clear();
    renaming_.reset();
    const auto [station, place] = std::exchange(place_, {});
    const std::string back = std::exchange(place_words_, {});
    if (place.empty()) {
        return;
    }
    // Blanks at the ends are no part of a star's name, and an empty one is none.
    const Path named = rule_place_name(document_, station, place);
    const JsonValue* name = named.empty() ? nullptr : document_.find(named);
    const Path at = name != nullptr && name->is_string() ? Path{words_file_of(document_), name->string} : Path{};
    const JsonValue* words = at.empty() ? nullptr : document_.find(at);
    const std::string said = words != nullptr && words->is_string() ? words->string : std::string{};
    if (words == nullptr || (!said.empty() && trimmed(said) == said)) {
        return;
    }
    // Both belong to the typing: one step takes all of it back.
    std::vector<Command> commands;
    if (const std::string kept = trimmed(said).empty() ? back : trimmed(said); !kept.empty()) {
        commands.push_back(set_value(at, text_value(kept)));
    } else {
        const std::string text = name->string;
        commands.push_back(erase_value(named));
        if (uses_of_text(document_, text) == 1) {
            erase_text(document_, text, commands);
        }
    }
    (void)document_.join(std::move(commands));
    renew();
    changed();
}

void Work::words_follow(const Plan& before) {
    if (!has_map_ || before.map != plan_.map || before.begin != own_begin(before)) {
        return;
    }
    Plan after = plan_;
    after.begin = own_begin(plan_);
    if (after.ends && before.ends && before.end == own_end(before)) {
        after.end = own_end(plan_);
    }
    if (after == plan_) {
        return;
    }
    auto more = plan_changes(document_, after);
    if (more && !more->empty() && document_.join(std::move(*more))) {
        renew();
    }
}

Work::RuleDid Work::change_rules(std::string step, std::string_view station,
                                 const std::function<RuleResult(const RuleEdit&)>& make, const std::string& same) {
    const std::string map{station};
    if (!same.empty() && same_rule_ == same) {
        // The step before was about the same: this one leads from where it began.
        if (document_.undo()) {
            renew();
            changed();
        }
    } else {
        finish_typing();
    }
    same_rule_.clear();
    const Plan before = plan_;
    auto made = make(RuleEdit{document_, map, galaxy_of_map(map)});
    if (!made) {
        return {.fault = made.error()};
    }
    if (made->commands.empty()) {
        return {.chosen = std::move(made->chosen), .member = std::move(made->member)};
    }
    if (const auto done = document_.change(std::move(step), std::move(made->commands)); !done) {
        OPENMOO2_LOG_WARN("editor", "refused: {}", done.error().en);
        return {.fault = done.error()};
    }
    renew();
    words_follow(before);
    changed();
    same_rule_ = same;
    return {.chosen = std::move(made->chosen), .member = std::move(made->member)};
}

Expected<std::string, Words> Work::type_id(std::string step, IdKind kind, std::string_view station,
                                           const std::string& now, const std::string& words) {
    const std::string map{station};
    if (!renaming_ || renaming_->kind != kind || renaming_->station != map || renaming_->now != now) {
        finish_typing();
        renaming_ = Naming{kind, map, now, now};
    }
    const Naming typing = *renaming_;
    if (typing.changed && document_.undo()) {
        renew();
    }
    renaming_ = Naming{kind, map, typing.first, typing.first};
    Ids taken = ids_of(document_, kind, map);
    taken.erase(typing.first);
    if (kind == IdKind::result) {
        taken.insert({"won", "lost"});
    }
    const std::string to = trimmed(words).empty() ? typing.first : id_from(words, taken);
    if (to != typing.first) {
        if (const auto done = rename_id(document_, kind, map, typing.first, to, std::move(step)); !done) {
            renew();
            changed();
            return Unexpected<Words>{done.error()};
        }
        renaming_ = Naming{kind, map, typing.first, to, true};
    }
    const Naming kept = *renaming_;
    renew();
    changed();
    renaming_ = kept;
    return kept.now;
}

Words Work::type_place(std::string step, std::string_view station, std::string_view place, const std::string& words) {
    const std::pair here{std::string{station}, std::string{place}};
    if (place_ != here) {
        finish_typing();
    }
    same_rule_.clear();
    renaming_.reset();
    OwnText own = own_text(document_, rule_place_name(document_, station, place), std::format("place.{}", place));
    if (own.at.empty()) {
        return {"There is no such place.", "Diesen Ort gibt es nicht."};
    }
    if (const auto done = document_.type(std::move(step), std::move(own.at), text_value(words), std::move(own.before));
        !done) {
        return done.error();
    }
    renew();
    changed();
    place_ = here;
    place_words_.clear();
    return {};
}

Target Work::target_of(const Point& point) const {
    return editor::target_of(
        document_, chart_, [this](std::string_view station) { return plan_of(station) != nullptr; }, point);
}

std::vector<Point> Work::points_of_map(std::string_view station) const {
    std::vector<Point> out;
    std::ranges::copy_if(points_, std::back_inserter(out), [&](const Point& p) { return p.station == station; });
    return out;
}

std::optional<Words> Work::still_named(const std::vector<Command>& commands) const {
    const auto missing = [](const Document& d) {
        std::size_t out = 0;
        for (const Finding& f : d.check()) {
            out += f.problem.fault == campaign::Fault::no_such_empire ||
                           f.problem.fault == campaign::Fault::speaker_not_on_map
                       ? std::size_t{1}
                       : std::size_t{0};
        }
        return out;
    };
    Document trial = document_;
    if (!trial.change("trial", commands) || missing(trial) <= missing(document_)) {
        return std::nullopt;
    }
    return Words{
        "An event or another goal speaks of this opponent. Change that first on the page \"Goals and events\".",
        "Ein Ereignis oder ein anderes Ziel spricht von diesem Gegner. Ändere das zuerst auf der Seite \"Ziele "
        "und Ereignisse\"."};
}

Work::Did Work::repair(std::string step, Point point) {
    switch (point.repair) {
        case Point::Repair::none:
            break;
        case Point::Repair::ending:
            return point.way ? add_station(std::move(step), StationKind::ending, *point.way) : Did{};
        case Point::Repair::begin:
            return change_chart(std::move(step), [&](const ChartEdit& edit) {
                return edit.lead(point.way.value_or(WayRef{}), point.station);
            });
        case Point::Repair::remove:
            return change_chart(std::move(step), [&](const ChartEdit& edit) { return edit.remove(point.station); });
        case Point::Repair::again:
            return change_chart(std::move(step),
                                [&](const ChartEdit& edit) { return edit.lead(point.way.value_or(WayRef{}), {}); });
        case Point::Repair::rule: {
            const RuleDid did = change_rules(std::move(step), point.station,
                                             [&](const RuleEdit& edit) { return edit.remove(point.at); });
            return {.fault = did.fault, .station = point.station};
        }
        case Point::Repair::plan:
            if (point.plan && show_map(point.plan->map)) {
                const Words fault = change(std::move(step), *point.plan);
                return {.fault = fault, .station = point.station};
            }
            break;
    }
    return {.station = point.station};
}

Words Work::type_title(std::string step, std::string_view station, const std::string& words) {
    if (station.empty()) {
        Words fault = type(Text::title, std::move(step), words);
        own_words_ = {title_path(document_), {own_title("en"), own_title("de")}};
        return fault;
    }
    const ChartStation* s = chart_.find(station);
    if (s == nullptr) {
        return {"There is no such station.", "Diese Station gibt es nicht."};
    }
    leave_rules();
    same_field_ = {};
    ChartEdit::OwnTitle own = ChartEdit{document_, chart_}.own_title(station);
    const Words title = own_station_title(chart_, s->kind);
    if (const auto done = document_.type(std::move(step), own.at, text_value(words), std::move(own.commands)); !done) {
        return done.error();
    }
    own_words_ = {own.at, title};
    renew();
    changed();
    return {};
}

Words Work::type_text(std::string step, const Path& named, const std::string& words, const Words& own) {
    leave_rules();
    same_field_ = {};
    OwnText text = own_text(document_, named);
    return type_at(std::move(step), text.at, std::move(text.before), words, own);
}

Words Work::type_at(std::string step, const Path& place, std::vector<Command> before, const std::string& words,
                    const Words& own) {
    if (place.empty()) {
        return {"There is no such text.", "Diesen Text gibt es nicht."};
    }
    if (const auto done = document_.type(std::move(step), place, text_value(words), std::move(before)); !done) {
        return done.error();
    }
    own_words_ = {place, own};
    renew();
    changed();
    return {};
}

// ---- two languages ----

Work::Did Work::begin_language(std::string step, std::string_view language) {
    finish_typing();
    std::vector<Command> commands = editor::begin_language(document_, language);
    if (commands.empty()) {
        return {.fault = {"The campaign has this language already.", "Diese Sprache hat die Kampagne schon."}};
    }
    if (const auto done = document_.change(std::move(step), std::move(commands)); !done) {
        return {.fault = done.error()};
    }
    renew();
    changed();
    return {};
}

Words Work::type_row(std::string step, const TextRow& row, const std::string& words) {
    const auto member = [&](std::size_t from_end) {
        const auto* name = row.named.size() > from_end
                               ? std::get_if<std::string>(&row.named[row.named.size() - 1 - from_end])
                               : nullptr;
        return name != nullptr ? std::string_view{*name} : std::string_view{};
    };
    // Left empty it gets back what it said, whatever it is. In the middle of the typing `row` has the words of the last
    // letter only, so those it began with are kept. Only a title that was blank before gets the program's words.
    if (member(0) == "title") {
        const auto kept = own_words_;
        Words fault = type_title(std::move(step), row.station, words);
        if (!fault.empty() || (!kept.first.empty() && kept.first == own_words_.first)) {
            own_words_ = kept;
        } else if (!trimmed(row.words).empty()) {
            own_words_.second = {row.words, row.words};
        }
        return fault;
    }
    if (member(0) == "name" && member(2) == "places") {
        const JsonValue* place = document_.find({row.named.begin(), row.named.end() - 1});
        if (place == nullptr) {
            return {"There is no such text.", "Diesen Text gibt es nicht."};
        }
        const std::pair here{row.station, parts::text_in(*place, "id")};
        const std::string kept = place_ == here && !place_words_.empty() ? place_words_ : trimmed(row.words);
        Words fault = type_place(std::move(step), here.first, here.second, words);
        if (fault.empty()) {
            place_words_ = kept;
        }
        return fault;
    }
    const auto began = [&](const Path& at) {
        return !at.empty() && own_words_.first == at ? own_words_.second : Words{row.words, row.words};
    };
    if (row.named.empty()) {  // a text of the script: no part of the campaign names it, it stands in the file alone
        const Path at{words_file_of(document_), row.key};
        leave_rules();
        same_field_ = {};
        return type_at(std::move(step), document_.find(at) != nullptr ? at : Path{}, {}, words, began(at));
    }
    return type_text(std::move(step), row.named, words, began(own_text(document_, row.named).at));
}

Words Work::type_translation(std::string step, const std::string& key, std::string_view language,
                             const std::string& words) {
    leave_rules();
    same_field_ = {};
    own_words_ = {};
    const std::vector<std::string> languages = languages_of(document_);
    if (languages.empty() || language == languages.front() ||
        std::ranges::find(languages, language) == languages.end()) {
        return {"There is no such language.", "Diese Sprache gibt es hier nicht."};
    }
    const Path at{campaign::text_file_name(language), key};
    std::vector<Command> before;
    if (document_.find(at) == nullptr) {
        before = translate(document_, key, language, words);
        if (before.empty()) {
            return {};  // no version, and none is wanted
        }
    }
    if (const auto done = document_.type(std::move(step), at, text_value(words), std::move(before)); !done) {
        return done.error();
    }
    translated_ = at;
    renew();
    changed();
    return {};
}

std::filesystem::path Work::table_path() const {
    return storage_ && !campaigns_.empty() ? tables_folder(campaigns_) / (storage_->folder().filename().native() +
                                                                          std::filesystem::path{".csv"}.native())
                                           : std::filesystem::path{};
}

Expected<std::filesystem::path, Words> Work::write_table(std::string_view other, bool german) {
    finish_typing();
    keep();
    if (!save_now()) {  // the table has the name of the campaign's folder
        return Unexpected{why_.en.empty() ? Words{"The campaign is not saved yet, so its table cannot be written.",
                                                  "Die Kampagne ist noch nicht gespeichert, also lässt sich ihre "
                                                  "Tabelle nicht schreiben."}
                                          : why_};
    }
    const std::filesystem::path file = table_path();
    std::error_code ec;
    if (!file.empty()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    if (file.empty() || ec || campaign::is_link(file.parent_path()) || campaign::is_link(file)) {
        return Unexpected{Words{
            std::format("The folder of the tables cannot be used: {}", ec ? ec.message() : "a link"),
            std::format("Der Ordner der Tabellen lässt sich nicht benutzen: {}", ec ? ec.message() : "ein Link")}};
    }
    // German spreadsheet programs expect a semicolon; reading knows both.
    const std::string text = table_file(text_table(other), german ? ';' : ',', german);
    if (text.size() > kMostTableBytes) {  // it could not be read again
        return Unexpected{
            Words{std::format("The table would have {} bytes, at most {} are possible.", text.size(), kMostTableBytes),
                  std::format("Die Tabelle hätte {} Bytes, möglich sind höchstens {}.", text.size(), kMostTableBytes)}};
    }
    // The same campaign may be open twice: only one looks at the file, keeps it and writes.
    const FolderLock alone{file.parent_path(), FolderLock::kWait, FolderLock::Reach::computer};
    if (alone.busy()) {
        return Unexpected{Words{"Another program is writing there just now. Try it once more.",
                                "Dort schreibt gerade ein anderes Programm. Versuche es noch einmal."}};
    }
    if (!alone.held()) {  // two programs could mix their tables, and nobody would see it
        return Unexpected{
            Words{"This folder cannot be locked against other programs, so no table is written here. Keep "
                  "your campaigns in a folder on a drive of this computer.",
                  "Dieser Ordner lässt sich nicht für andere Programme sperren, darum wird hier keine "
                  "Tabelle geschrieben. Lege deine Kampagnen in einen Ordner auf der Festplatte dieses "
                  "PCs."}};
    }
    const std::span<const std::uint8_t> view = bytes_of(text);
    std::vector<std::uint8_t> bytes{view.begin(), view.end()};
    const auto problem = replace_known_file(
        file, table_.empty() ? std::nullopt : std::optional<std::span<const std::uint8_t>>{table_}, bytes, kPatience);
    if (problem) {
        return Unexpected{file_words(path_to_text(file), *problem, bytes.size())};
    }
    OPENMOO2_LOG_INFO("editor", "the table of the texts is written: {}, {} bytes", log::path_str(file), bytes.size());
    table_ = std::move(bytes);
    return file;
}

Expected<TableTaken, Words> Work::take_table(std::string step, bool over) {
    finish_typing();
    const std::filesystem::path file = table_path();
    if (file.empty() || campaign::is_link(file)) {
        return Unexpected{
            Words{"There is no table yet. Write one first.", "Es gibt noch keine Tabelle. Schreibe zuerst eine."}};
    }
    const auto read = read_file_text(file, kMostTableBytes, kPatience);
    if (!read) {
        std::error_code ec;
        if (!std::filesystem::exists(file, ec)) {
            return Unexpected{Words{std::format("There is no table. It belongs here: {}", path_to_text(file)),
                                    std::format("Es gibt keine Tabelle. Sie gehört hierher: {}", path_to_text(file))}};
        }
        return Unexpected{Words{std::format("The table: {}", read.error().text()),
                                std::format("Die Tabelle: {}", read.error().text_de())}};
    }
    auto taken = read_table_file(document_, *read, over && *read == asked_table_);
    asked_table_ = taken && taken->asked > 0 ? *read : std::string{};
    if (!taken) {
        OPENMOO2_LOG_WARN("editor", "the table is not taken: {}", log::untrusted(taken.error().en));
        return Unexpected{std::move(taken.error())};
    }
    if (!taken->commands.empty()) {
        if (const auto done = document_.change(std::move(step), std::move(taken->commands)); !done) {
            return Unexpected{done.error()};
        }
        taken->commands.clear();
        renew();
        changed();
    }
    // The file stays one of somebody else, also when it was read: what was not taken, or is taken back, stands nowhere
    // but there, so a copy is kept before it is written over.
    OPENMOO2_LOG_INFO("editor", "a table is taken: {} texts, {} as before, {} lines left out", taken->texts,
                      taken->same, taken->left);
    return std::move(*taken);
}

// What is still being typed is finished first, in its own step: else Redo would bring back a text that was left empty,
// and nobody would fill it or take it away any more.
bool Work::undo() {
    leave_rules();
    finish_texts();
    same_field_ = {};
    words_typed_ = false;
    if (!document_.undo()) {
        return false;
    }
    renew();
    changed();
    return true;
}

bool Work::redo() {
    leave_rules();
    finish_texts();
    same_field_ = {};
    words_typed_ = false;
    if (!document_.redo()) {
        return false;
    }
    renew();
    changed();
    return true;
}

// ---- saving ----

// The folder of a new campaign, called as its title; then it is one that was opened.
std::optional<Words> Work::make_folder() {
    const auto fault = [](const std::string& why) {
        return Words{std::format("The folder of the campaign cannot be made: {}", why),
                     std::format("Der Ordner der Kampagne lässt sich nicht anlegen: {}", why)};
    };
    if (campaigns_.empty()) {
        return fault("-");
    }
    const std::filesystem::path root = work_folder(campaigns_);
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    if (ec) {
        return fault(ec.message());
    }
    std::filesystem::path folder;
    // Windows makes no folder with the name of a device. The same on every system: a campaign may move.
    std::vector<std::string> taken{"con", "prn", "aux", "nul"};
    for (int n = 1; n <= 9; ++n) {
        taken.push_back(std::format("com{}", n));
        taken.push_back(std::format("lpt{}", n));
    }
    for (int n = 0;; ++n) {
        const std::string name = free_id(id_from(plan_.title), taken);
        folder = root / name;
        if (std::filesystem::create_directory(folder, ec)) {
            break;
        }
        constexpr int kMostTries = 1000;
        if (ec || n == kMostTries) {
            return fault(ec ? ec.message() : name);
        }
        taken.push_back(name);
    }
    // From here on a fault takes the new folder away again: it is tried once more in a few seconds.
    const auto take_away = [&](Words why) {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
        return why;
    };
    // campaign.json comes last: without it the folder is no campaign.
    const campaign::PackageFiles files = document_.files();
    std::vector<const std::pair<std::string, std::string>*> order;
    for (const auto& file : files.files) {
        order.push_back(&file);
    }
    std::ranges::stable_sort(order, {}, [](const auto* file) { return file->first == "campaign.json"; });
    for (const auto* file : order) {
        const std::filesystem::path path = folder / std::filesystem::path{file->first};
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return take_away(fault(ec.message()));
        }
        if (replace_file(path, bytes_of(file->second))) {
            return take_away(fault(file->first));
        }
    }
    auto opened = Storage::open(folder, copies_folder(campaigns_) / folder.filename());
    if (!opened) {
        return take_away(fault(opened.error().front().text));
    }
    storage_.emplace(std::move(opened->storage));
    OPENMOO2_LOG_INFO("editor", "the campaign lies in {}", log::path_str(folder));
    return std::nullopt;
}

bool Work::save_now() {
    if (lamp_ == Lamp::untouched || lamp_ == Lamp::saved) {
        return true;
    }
    if (lamp_ == Lamp::outside) {
        return false;
    }
    waited_ = 0;
    if (!storage_) {
        if (auto fault = make_folder()) {
            why_ = std::move(*fault);
            lamp_ = Lamp::not_saved;
            OPENMOO2_LOG_WARN("editor", "not saved: {}", why_.en);
            return false;
        }
    }
    SaveResult result = storage_->save(document_, now());
    why_ = std::move(result.why);
    lamp_ = result.state == SaveResult::State::saved     ? Lamp::saved
            : result.state == SaveResult::State::changed ? Lamp::outside
                                                         : Lamp::not_saved;
    if (lamp_ != Lamp::saved) {
        OPENMOO2_LOG_WARN("editor", "not saved: {}", why_.en);
    }
    return lamp_ == Lamp::saved;
}

bool Work::rescue() {
    finish_typing();
    if (save_now() || rescued_) {
        return true;
    }
    if (lamp_ == Lamp::outside && storage_ && storage_->copies() != nullptr) {
        const auto kept = storage_->copies()->keep(document_.files(), CopyKind::outside, now());
        rescued_ = kept.has_value();
        if (!rescued_) {
            why_ = kept.error();
        }
    }
    return rescued_;
}

void Work::tick(int milliseconds) {
    if (lamp_ != Lamp::saving && lamp_ != Lamp::not_saved) {
        return;
    }
    waited_ += milliseconds;
    const int wait = lamp_ == Lamp::not_saved ? kTryAgain : storage_ ? kSaveAfter : kFirstSaveAfter;
    if (waited_ >= wait) {
        (void)save_now();
    }
}

void Work::look_outside() {
    if (storage_ && storage_->changed_outside()) {
        lamp_ = Lamp::outside;
    }
}

Words Work::take_outside() {
    if (!storage_) {
        return {};
    }
    // What is done next begins with the files of the other one: it takes no step of before back. And Undo leads back to
    // the own version as it was meant: a text that was just emptied is none, or has its words again.
    finish_typing();
    if (const auto taken = storage_->take_outside(document_, now()); !taken) {
        return taken.error();
    }
    lamp_ = Lamp::saved;
    renew();
    return {};
}

Words Work::keep_mine() {
    if (!storage_) {
        return {};
    }
    if (const auto kept = storage_->keep_mine(now()); !kept) {
        return kept.error();
    }
    lamp_ = Lamp::saving;
    return save_now() ? Words{} : why_;
}

}  // namespace openmoo2::editor
