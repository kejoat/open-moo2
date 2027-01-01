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
#include "text_rule.hpp"

namespace openmoo2::editor {
namespace {

constexpr int kSaveAfter = 1000;       // milliseconds without a change
constexpr int kFirstSaveAfter = 3000;  // the folder gets the name of the campaign: its title is typed to the end first
constexpr int kTryAgain = 5000;        // after a fault
constexpr int kLongest = 10'000;       // from the first change that is not saved, also while somebody types
constexpr int kBeside = 300'000;       // between two times the own version is kept while the question is open (#2888)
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

// The title of the campaign, where campaign.json names it.
Path campaign_title() {
    return {std::string{parts::kMain}, std::string{"package"}, std::string{"title"}};
}

// The text at a path as the rule knows it: its file and its name.
TextName name_of(const Path& at) {
    return {std::get<std::string>(at.front()), std::get<std::string>(at.back())};
}

// The words of the main language that a part shows, as they stand there.
std::string words_shown(const Document& document, const Path& named) {
    const JsonValue* name = document.find(named);
    const JsonValue* words =
        name != nullptr && name->is_string() ? document.find({words_file_of(document), name->string}) : nullptr;
    return words != nullptr && words->is_string() ? words->string : std::string{};
}

// Which texts get other words when a map becomes `to`.
std::set<TextName> meant_by(const Document& document, const Plan& from, const Plan& to) {
    std::set<TextName> out;
    const auto add = [&](const Path& named) {
        if (const JsonValue* name = named.empty() ? nullptr : document.find(named);
            name != nullptr && name->is_string()) {
            out.emplace(words_file_of(document), name->string);
        }
    };
    if (from.title != to.title) {
        add(campaign_title());
    }
    if (from.begin != to.begin) {
        add(begin_named(document, to.map));
    }
    if (from.end != to.end) {
        add(end_named(document, to.map));
    }
    for (const Task& t : to.tasks) {
        const auto was = std::ranges::find(from.tasks, t.id, &Task::id);
        if (t.card == Card::settle && (was == from.tasks.end() || was->name != t.name || was->place != t.place)) {
            add(name_named(document, t.place, to.map));
        }
    }
    return out;
}

// The guide lets go of an ending with several pages. A page of it that still has the program's words about the goals
// follows them all the same (#2798). `document` = with the commands that are there already.
void pages_follow(const Document& document, const Plan& from, const Plan& to, std::vector<Command>& commands,
                  std::set<TextName>& meant) {
    const std::string was = own_end(from), now = own_end(to);
    if (was == now) {
        return;
    }
    Ids fresh;
    for (const Path& named : end_pages_named(document, to.map)) {
        if (words_shown(document, named) != was) {
            continue;
        }
        OwnText text = own_text(document, named, {}, &fresh);  // another part that shares it keeps the old words
        if (text.before.empty()) {
            meant.insert(name_of(text.at));
        }
        std::ranges::move(text.before, std::back_inserter(commands));
        commands.push_back(set_value(std::move(text.at), text_value(now)));
    }
}

// A plan that was made while a text was being typed (`was`), with the words that stand there now that it is finished.
void follow(Plan& to, const Plan& was, const Plan& now) {
    const auto words = [](std::string& wanted, const std::string& before, const std::string& after) {
        wanted = wanted == before ? after : wanted;
    };
    words(to.title, was.title, now.title);
    words(to.begin, was.begin, now.begin);
    words(to.end, was.end, now.end);
    for (Task& t : to.tasks) {
        const auto before = std::ranges::find(was.tasks, t.id, &Task::id);
        const auto after = std::ranges::find(now.tasks, t.id, &Task::id);
        if (before != was.tasks.end() && after != now.tasks.end()) {
            words(t.name, before->name, after->name);
        }
    }
}

}  // namespace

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
    std::unique_ptr<Work> out{new Work(std::move(opened->document), std::move(campaigns), std::move(look))};
    out->storage_.emplace(std::move(opened->storage));
    out->taken_back_ = out->storage_->take_note();
    // A saving that was cut off goes on by itself; another version in the folder is the author's to judge.
    out->lamp_ = opened->state == SaveResult::State::saved  ? Lamp::saved
                 : opened->state == SaveResult::State::kept ? Lamp::saving
                                                            : Lamp::outside;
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

void Work::renew(bool defer_check) {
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
    // Keep the chart and fields live, but give the author time to type the next letter (#2684).
    if (defer_check) {
        check_in_ = 300;
        points_.clear();
        more_behind_ = false;
        untold_ = 0;
        advice_ = {.kind = Advice::Kind::look, .text = {"Checking ...", "Prüfe ..."}};
    } else {
        judge();
    }
}

// A field or a save needs the result now, even when the last letter has only just arrived.
void Work::finish_check() {
    if (checking()) {
        judge();
    }
}

bool Work::show_map(std::string_view station) {
    if (plan_of(station) == nullptr) {
        return false;
    }
    if (map_ != station) {
        finish_typing();
        map_ = station;
        // Only another map is shown, the campaign is the same: what the switch of the ships brings back stays (#2851).
        const std::vector<ChartStation> before = std::move(chart_.stations);
        renew();
        for (std::size_t i = 0; i < std::min(before.size(), chart_.stations.size()); ++i) {
            chart_.stations[i].ships_off = before[i].ships_off;
            chart_.stations[i].bring_off = before[i].bring_off;
        }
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
    if (checking()) {
        return false;
    }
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

void Work::call_by(RuleNames names) {
    if (!names_.data && names.data) {  // they stay the same while the editor is open
        names_ = std::move(names);
        judge();
    }
}

// The guide's own checks know a repair, so they go first; what the game itself refuses stops the start in any case.
void Work::judge() {
    check_in_ = 0;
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
        typed_ && typed_->asks ? std::string_view{map_} : std::string_view{}, names_);
    advice_ = has_map_ && !facts_.stars.empty() ? advice_for(plan_, facts_) : Advice{};
    if (only_in_file(document_, plan_, advice_)) {
        advice_.repaired.reset();
        advice_.button = {};
    }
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
    unsaved_ = lamp_ == Lamp::saving || lamp_ == Lamp::outside ? unsaved_ : 0;
    if (lamp_ != Lamp::outside) {
        lamp_ = Lamp::saving;
    }
}

// ---- the one way to the files (docs/design/campaign-editor-steps.md section 3.17) ----
// Whatever writes into the campaign goes through type_into(), carry_out() or, for a ready-made story, tell_story(), and
// each asks kept() first. Only undo, redo and TAKE IT do not: they lead to a state that was there as a whole.

Words Work::kept(const Document& after, const Meant& meant) const {
    const auto lost = lost_text(document_, after, meant);
    return lost ? words_of_loss(*lost) : Words{};
}

Words Work::carry_out(std::string step, std::vector<Command> commands, const Meant& meant, Into into) {
    const auto refused = [](Words why) {
        OPENMOO2_LOG_WARN("editor", "refused: {}", log::untrusted(why.en));
        return why;
    };
    Document trial = document_.without_steps();
    if (const auto tried = trial.change({}, commands); !tried) {
        return refused(tried.error());
    }
    if (Words fault = kept(trial, meant); !fault.empty()) {
        return fault;
    }
    if (into == Into::last_step && document_.join(commands)) {
        return {};
    }
    const auto done = document_.change(std::move(step), std::move(commands));
    return done ? Words{} : refused(done.error());
}

// Another field than the one before: that one is finished first, so its text is right before anything looks at it.
void Work::begin_typing(const Path& who) {
    if (!typed_ || typed_->who != who) {
        finish_typing();
    }
}

Words Work::type_into(std::string step, Typed how, OwnText own, const std::string& words) {
    if (own.at.empty()) {
        return {"There is no such text.", "Diesen Text gibt es nicht."};
    }
    const bool goes_on = typed_ && typed_->at == own.at;
    if (!goes_on) {  // the first letter: from here on only this one text gets other words
        // What the part shows now, before it gets a text of its own: something else than a text, a list by a slip, is
        // not written over either way.
        const JsonValue* named = how.who.front() == Step{std::string{parts::kMain}} ? document_.find(how.who) : nullptr;
        const Path old = named != nullptr && named->is_string() ? Path{own.at.front(), named->string} : own.at;
        const JsonValue* there = document_.find(old);
        Document trial = document_.without_steps();
        if (const auto tried =
                trial.type({}, there != nullptr && !there->is_string() ? old : own.at, text_value(words), own.before);
            !tried) {
            return tried.error();
        }
        if (Words fault = kept(trial, {.words = {name_of(own.at)}}); !fault.empty()) {
            return fault;
        }
        how.at = own.at;
    }
    if (const auto done = document_.type(std::move(step), std::move(own.at), text_value(words), std::move(own.before));
        !done) {
        return done.error();
    }
    if (!goes_on) {
        typed_ = std::move(how);
    }
    renew(true);
    changed();
    return {};
}

// What was typed so far, without the blanks at its ends.
std::string Work::said_so_far() const {
    const JsonValue* now = typed_ ? document_.find(typed_->at) : nullptr;
    return now != nullptr && now->is_string() ? trimmed(now->string) : std::string{};
}

// All that belongs to the typing is one step: also the words that an empty field gets, or that its text goes.
bool Work::finish_typing() {
    same_field_ = {};
    same_rule_.clear();
    renaming_.reset();
    const std::string kept_words = said_so_far();
    const std::optional<Typed> typed = std::exchange(typed_, std::nullopt);
    if (!typed) {
        document_.finish_typing();
        finish_check();
        return false;
    }
    const bool german = plan_.language == "de";
    const auto say = [&](const Words& words) { return german ? words.de : words.en; };
    std::vector<Command> commands;
    if (!kept_words.empty()) {
        // Blanks at the ends of a star's name are no part of it.
        const JsonValue* now = document_.find(typed->at);
        if (now->string != kept_words && names_a_star(document_, name_of(typed->at).second)) {
            commands.push_back(set_value(typed->at, text_value(kept_words)));
        }
    } else {
        switch (typed->empty) {
            case Typed::Empty::back:
                commands.push_back(set_value(typed->at, text_value(say(typed->back))));
                break;
            case Typed::Empty::begin:
                commands.push_back(set_value(typed->at, text_value(own_begin(plan_))));
                break;
            case Typed::Empty::end:
                commands.push_back(set_value(typed->at, text_value(own_end(plan_))));
                break;
            case Typed::Empty::title: {
                const ChartStation* s = chart_.find(typed->station);
                const Words own =
                    s != nullptr ? own_station_title(chart_, s->kind) : Words{own_title("en"), own_title("de")};
                commands.push_back(set_value(typed->at, text_value(say(own))));
                break;
            }
            case Typed::Empty::none:
                commands.push_back(erase_value(typed->at));
                break;
            case Typed::Empty::nameless: {
                const std::string text = name_of(typed->at).second;
                commands.push_back(erase_value(typed->who));
                if (uses_of_text(document_, text) == 1) {
                    erase_text(document_, text, commands);
                }
                break;
            }
            case Typed::Empty::stays:
                break;
        }
    }
    const bool other = !commands.empty();
    const Words fault =
        other ? carry_out("typing", std::move(commands), {.words = {name_of(typed->at)}}, Into::last_step) : Words{};
    if (!fault.empty()) {
        // The longer words have no room in the file, perhaps: the text says again what it said before the typing, and
        // nothing blank is left for Redo or for the next saving (#2758).
        document_.drop_last();
        taken_back_ = {std::format("The text says again what it said before: {}", fault.en),
                       std::format("Der Text sagt wieder, was er vorher sagte: {}", fault.de)};
    }
    document_.finish_typing();
    if (other || typed->asks) {
        renew();
    } else {
        finish_check();
    }
    if (other) {
        changed();
    }
    return !fault.empty();
}

// A step that was taken back for a new one, which was refused, is there again.
void Work::step_back_in() {
    if (document_.redo()) {
        renew();
        changed();
    }
}

Words Work::set_field(std::string step, const Task& value, FieldKind field) {
    // The step before is taken back when it was about the same field, so this one leads from where it began.
    const std::pair same{value.id, field};
    const bool again = same_field_ == same && document_.undo();
    if (again) {
        renew();
        changed();  // the files hold the value before, also when nothing is different in the end
    } else {
        finish_typing();
    }
    Plan to = plan_;
    const auto task = std::ranges::find(to.tasks, value.id, &Task::id);
    if (task == to.tasks.end()) {
        if (again) {
            step_back_in();
        }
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
    if (!fault.empty() && again) {  // what was taken before stays, with its step
        step_back_in();
        same_field_ = same;
        return fault;
    }
    // Back at the value it had at first: there is no step to go on with.
    same_field_ = fault.empty() && document_.steps() > steps ? std::pair{value.id, field}
                                                             : std::pair{std::string{}, FieldKind::none};
    return fault;
}

// Another people of the player changes the galaxies of all maps, and an opponent cannot have it, too.
Expected<Work::Change, Words> Work::commands_for(const Plan& to) {
    auto first = plan_changes(document_, to);
    if (!first) {
        return Unexpected<Words>{first.error()};
    }
    Change out{.commands = std::move(*first), .words = meant_by(document_, plan_, to)};
    if (to.race == plan_.race) {
        return out;
    }
    // One made by hand would keep the galaxy of the old people, and the game would refuse it.
    for (const ChartStation& s : chart_.stations) {
        const JsonValue* galaxy = s.kind == StationKind::map && s.by_hand
                                      ? document_.find({std::string{parts::kMain}, std::string{parts::kStations},
                                                        s.node, std::string{"galaxy"}})
                                      : nullptr;
        // Technologies the player has there by hand are meant for his people, too (#2759).
        const std::vector<JsonValue>* empires =
            galaxy != nullptr
                ? &parts::list_in(*document_.find({std::string{parts::kMain}, std::string{parts::kStations}, s.node}),
                                  "empires")
                : nullptr;
        const bool by_people = empires != nullptr && std::ranges::any_of(*empires, [](const JsonValue& e) {
                                   return parts::text_in(e, "control") == "human" &&
                                          (e.find("knows") != nullptr || e.find("lacks") != nullptr);
                               });
        if (galaxy != nullptr && (by_people || !parts::text_in(*galaxy, "fingerprint").empty())) {
            return Unexpected<Words>{
                Words{std::format("The map \"{}\" was made by hand and fits this race only. Change it in the files "
                                  "of the campaign.",
                                  s.title),
                      std::format("Die Karte \"{}\" wurde von Hand gemacht und gilt nur für dieses Volk. Ändere sie in "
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
        const Plan after = fitted(before, std::move(other), *was, *now);
        const auto more = plan_changes(document_, after);
        if (!more) {
            return Unexpected<Words>{more.error()};
        }
        out.commands.insert(out.commands.end(), more->begin(), more->end());
        out.words.merge(meant_by(document_, before, after));
    }
    return out;
}

Words Work::change(std::string step, Plan to) {
    const Plan was = plan_;
    finish_typing();
    follow(to, was, plan_);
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
    auto what = commands_for(to);
    if (!what) {
        OPENMOO2_LOG_WARN("editor", "refused: {}", what.error().en);
        return what.error();
    }
    if (to.rivals.size() < plan_.rivals.size()) {
        if (const auto named = still_named(what->commands)) {
            return *named;
        }
    }
    if (Document trial = document_.without_steps(); trial.change({}, what->commands)) {
        pages_follow(trial, plan_, to, what->commands, what->words);
    }
    if (what->commands.empty() && plan_ == to) {
        return {};  // nothing was different
    }
    if (!what->commands.empty()) {
        if (Words fault = carry_out(std::move(step), std::move(what->commands), {.words = std::move(what->words)});
            !fault.empty()) {
            return fault;
        }
    }
    facts_ = std::move(facts);
    facts_of_ = mark_of(to);
    renew();
    changed();
    return {};
}

Words Work::type(Text text, std::string step, const std::string& words, std::string_view place) {
    Typed how;
    switch (text) {
        case Text::title:  // left empty it stays so, and the guide asks for it
            how = {.who = campaign_title(), .empty = Typed::Empty::stays};
            break;
        case Text::begin:
            how = {.who = begin_named(document_, plan_.map), .empty = Typed::Empty::begin};
            break;
        case Text::end:
            how = {.who = end_named(document_, plan_.map), .empty = Typed::Empty::end};
            break;
        case Text::place:
            how = {.who = name_named(document_, place, plan_.map), .empty = Typed::Empty::stays, .asks = true};
            break;
    }
    begin_typing(how.who);
    OwnText own = text == Text::title ? title_text(document_) : own_text(document_, how.who);
    return type_into(std::move(step), std::move(how), std::move(own), words);
}

Words Work::another_galaxy(std::string step, std::uint32_t seed) {
    const std::uint32_t left = plan_.seed;
    Plan to = plan_;
    to.seed = seed;
    Words fault = change(std::move(step), std::move(to));
    if (fault.empty() && left != seed) {
        seeds_.push_back({.map = plan_.map, .left = left, .now = seed});
    }
    return fault;
}

const Work::LeftGalaxy* Work::left_galaxy() const noexcept {
    const auto last = std::ranges::find_if(
        seeds_.rbegin(), seeds_.rend(), [&](const LeftGalaxy& g) { return g.map == plan_.map && g.now == plan_.seed; });
    return last != seeds_.rend() ? &*last : nullptr;
}

bool Work::has_galaxy_before() const noexcept {
    return has_map_ && left_galaxy() != nullptr;
}

Words Work::galaxy_before(std::string step) {
    const LeftGalaxy* last = left_galaxy();
    if (last == nullptr) {
        return {};
    }
    Plan to = plan_;
    to.seed = last->left;
    return change(std::move(step), std::move(to));
}

// ---- the chart ----

Work::Did Work::done(ChartResult change, std::string step) {
    if (!change) {
        return {.fault = change.error()};
    }
    if (change->commands.empty()) {
        return {.station = change->chosen};
    }
    // New parts bring their own texts, and those of a part that goes may go with it: no other text gets other words but
    // those the step itself names.
    if (Words fault = carry_out(std::move(step), std::move(change->commands), {.words = std::move(change->words)});
        !fault.empty()) {
        return {.fault = std::move(fault)};
    }
    renew();
    changed();
    return {.station = change->chosen};
}

Work::Did Work::change_chart(std::string step, const std::function<ChartResult(const ChartEdit&)>& make) {
    finish_typing();
    return done(make(ChartEdit{document_, chart_}), std::move(step));
}

Work::Did Work::toggle_fleet(std::string step, const std::string& station, bool designs) {
    std::optional<JsonValue> off;
    const Did did = change_chart(std::move(step), [&](const ChartEdit& edit) {
        if (const JsonValue* now = edit.ships_of(station); !designs && now != nullptr) {
            off = *now;
        }
        const ChartStation* s = chart_.find(station);
        return edit.toggle_fleet(station, designs, s != nullptr && s->ships_off ? &*s->ships_off : nullptr);
    });
    if (const auto s = std::ranges::find(chart_.stations, station, &ChartStation::id);
        off && did.fault.empty() && s != chart_.stations.end()) {
        s->ships_off = std::move(off);
    }
    return did;
}

Work::Did Work::toggle_bring(std::string step, const std::string& station) {
    std::optional<JsonValue> off;
    const Did did = change_chart(std::move(step), [&](const ChartEdit& edit) {
        const ChartStation* s = chart_.find(station);
        if (s != nullptr && s->brings) {
            if (const JsonValue* bring = document_.find(
                    {std::string{parts::kMain}, std::string{parts::kStations}, s->node, std::string{"bring"}})) {
                off = *bring;
            }
        }
        return edit.set_bring(station, s != nullptr && !s->brings,
                              s != nullptr && s->bring_off ? &*s->bring_off : nullptr);
    });
    if (const auto s = std::ranges::find(chart_.stations, station, &ChartStation::id);
        off && did.fault.empty() && s != chart_.stations.end()) {
        s->bring_off = std::move(off);
    }
    return did;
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
    if (Words fault = kept(*made, {.story = true}); !fault.empty()) {
        renew();
        return {.fault = std::move(fault)};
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

// What nobody has touched in the words of the map speaks of the goals as they are after the step. Both are one step,
// tried together: an ending that praises what nobody asks for any more is worse than a goal that has no room (#2793).
Expected<Work::Change, Words> Work::with_words(std::vector<Command> commands) const {
    Change out{.commands = std::move(commands)};
    Document trial = document_.without_steps();
    if (!has_map_ || !trial.change({}, out.commands)) {
        return out;  // whoever carries it out says why it cannot be
    }
    const auto now = read_plan(trial, map_);
    if (!now) {
        return out;  // it has become a map made by hand
    }
    Plan after = *now;
    if (plan_.begin == own_begin(plan_)) {
        after.begin = own_begin(*now);
    }
    if (after.ends && plan_.ends && plan_.end == own_end(plan_)) {
        after.end = own_end(*now);
    }
    if (after != *now) {
        auto more = plan_changes(trial, after);
        if (!more) {
            return Unexpected<Words>{more.error()};
        }
        out.words = meant_by(trial, *now, after);
        const bool taken = trial.change({}, *more).has_value();
        std::ranges::move(*more, std::back_inserter(out.commands));
        if (!taken) {
            return out;  // whoever carries it out says why
        }
    }
    pages_follow(trial, plan_, after, out.commands, out.words);
    return out;
}

Work::RuleDid Work::change_rules(std::string step, std::string_view station,
                                 const std::function<RuleResult(const RuleEdit&)>& make, const std::string& same) {
    const std::string map{station};
    // The step before was about the same: this one leads from where it began.
    const bool again = !same.empty() && same_rule_ == same && document_.undo();
    if (again) {
        renew();
        changed();
    } else {
        finish_typing();
    }
    same_rule_.clear();
    const auto refused = [&](Words fault) {
        if (again) {  // what was taken before stays, with its step
            step_back_in();
            same_rule_ = same;
        }
        return RuleDid{.fault = std::move(fault)};
    };
    auto made = make(RuleEdit{document_, map, galaxy_of_map(map)});
    if (!made) {
        return refused(made.error());
    }
    if (made->commands.empty()) {
        return {.chosen = std::move(made->chosen), .member = std::move(made->member)};
    }
    auto whole = with_words(std::move(made->commands));
    if (Words fault = whole ? carry_out(std::move(step), std::move(whole->commands), {.words = std::move(whole->words)})
                            : whole.error();
        !fault.empty()) {
        return refused(std::move(fault));
    }
    renew();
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
    // Each letter leads from the first name to a new one, so the step before is taken back, and what the game says
    // about the first name is asked once.
    Naming typing = *std::exchange(renaming_, std::nullopt);
    if (typing.changed) {
        (void)document_.undo();
    }
    Ids taken = ids_of(document_, kind, map);
    taken.erase(typing.first);
    if (kind == IdKind::result) {
        taken.insert({"won", "lost"});
    }
    const std::string to = trimmed(words).empty() ? typing.first : id_from(words, taken);
    const auto done = rename_id(document_, kind, map, typing.first, to, std::move(step), &typing.known);
    if (!done) {
        // The name as far as it was typed: the field shows it, too.
        if (typing.changed) {
            (void)document_.redo();
        }
        renaming_ = std::move(typing);
        return Unexpected<Words>{done.error()};
    }
    typing.now = to;
    typing.changed = typing.now != typing.first;
    renaming_ = std::move(typing);
    renew(true);
    changed();
    return renaming_->now;
}

Words Work::type_place(std::string step, std::string_view station, std::string_view place, const std::string& words) {
    return type_name(std::move(step), station, place, words, {});
}

// `back`: what the name is again when the field is left empty; "" = the place has none any more.
Words Work::type_name(std::string step, std::string_view station, std::string_view place, const std::string& words,
                      const std::string& back) {
    Typed how{.who = rule_place_name(document_, station, place),
              .empty = back.empty() ? Typed::Empty::nameless : Typed::Empty::back,
              .back = {back, back}};
    if (how.who.empty()) {
        return {"There is no such place.", "Diesen Ort gibt es nicht."};
    }
    begin_typing(how.who);
    OwnText own = own_text(document_, how.who, std::format("place.{}", place));
    return type_into(std::move(step), std::move(how), std::move(own), words);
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
    Document trial = document_.without_steps();
    if (!trial.change({}, commands) || missing(trial) <= missing(document_)) {
        return std::nullopt;
    }
    return Words{
        "An event or another goal speaks of this opponent. Change that first on the page \"Goals and events\".",
        "Ein Ereignis oder ein anderes Ziel spricht von diesem Gegner. Ändere das zuerst auf der Seite \"Ziele "
        "und Ereignisse\"."};
}

Work::Did Work::repair(std::string step, Point point) {
    if (typed_) {
        // The points are made anew when the typing is finished: the one that was pressed may have been about those very
        // words, and be gone by now.
        finish_typing();
        const auto still = std::ranges::find_if(points_, [&](const Point& p) {
            return p.repair == point.repair && p.station == point.station && p.text.en == point.text.en &&
                   p.file == point.file && p.text_key == point.text_key && p.where == point.where && p.at == point.at &&
                   p.way == point.way && p.task == point.task;
        });
        if (still == points_.end()) {
            return {.station = point.station};
        }
        point = *still;
    }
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
            // The program's words of that map follow its goals, so it is the one that is shown (#2889). One made by
            // hand has no such words, and the map shown stays.
            (void)show_map(point.station);
            const RuleDid did = change_rules(std::move(step), point.station,
                                             [&](const RuleEdit& edit) { return edit.remove(point.at); });
            return {.fault = did.fault, .station = point.station};
        }
        case Point::Repair::blank: {
            const Path at{point.file, point.text_key};
            const JsonValue* now = document_.find(at);
            const std::string bare = now != nullptr && now->is_string() ? trimmed(now->string) : std::string{};
            if (bare.empty() || bare == now->string) {
                break;
            }
            std::vector<Command> one;
            one.push_back(set_value(at, text_value(bare)));
            if (Words fault = carry_out(std::move(step), std::move(one), {.words = {name_of(at)}}); !fault.empty()) {
                return {.fault = std::move(fault), .station = point.station};
            }
            renew();
            changed();
            break;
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
    return type_title_of(std::move(step), station, words, {});
}

// `back`: what the title is again when the field is left empty; "" = it gets the words of the program.
Words Work::type_title_of(std::string step, std::string_view station, const std::string& words,
                          const std::string& back) {
    const ChartStation* s = chart_.find(station);
    if (s == nullptr && !station.empty()) {
        return {"There is no such station.", "Diese Station gibt es nicht."};
    }
    Typed how{.who = s == nullptr ? campaign_title()
                                  : Path{std::string{parts::kMain}, std::string{parts::kStations}, s->node,
                                         std::string{"title"}},
              .empty = back.empty() ? Typed::Empty::title : Typed::Empty::back,
              .back = {back, back},
              .station = std::string{station}};
    begin_typing(how.who);
    OwnText own;
    if (station.empty()) {
        own = title_text(document_);
    } else {
        ChartEdit::OwnTitle of_station = ChartEdit{document_, chart_}.own_title(station);
        own = {.before = std::move(of_station.commands), .at = std::move(of_station.at)};
    }
    return type_into(std::move(step), std::move(how), std::move(own), words);
}

Words Work::type_text(std::string step, const Path& named, const std::string& words, const Words& own) {
    begin_typing(named);
    return type_into(std::move(step), {.who = named, .empty = Typed::Empty::back, .back = own},
                     own_text(document_, named), words);
}

// ---- two languages ----

Work::Did Work::begin_language(std::string step, std::string_view language) {
    finish_typing();
    std::vector<Command> commands = editor::begin_language(document_, language);
    if (commands.empty()) {
        return {.fault = {"The campaign has this language already.", "Diese Sprache hat die Kampagne schon."}};
    }
    if (Words fault = carry_out(std::move(step), std::move(commands), {}); !fault.empty()) {
        return {.fault = std::move(fault)};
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
    // Left empty it gets back what it said before the first letter. Only a title that was blank before gets the
    // program's words.
    const Path script{words_file_of(document_), row.key};  // no part of the campaign names it, the file alone has it
    begin_typing(row.named.empty() ? script : row.named);
    const JsonValue* alone = row.named.empty() ? document_.find(script) : nullptr;
    const std::string said = !row.named.empty() ? words_shown(document_, row.named)
                             : alone != nullptr ? alone->string
                                                : std::string{};
    if (member(0) == "title") {
        return type_title_of(std::move(step), row.station, words, trimmed(said).empty() ? std::string{} : said);
    }
    if (member(0) == "name" && member(2) == "places") {
        const JsonValue* place = document_.find({row.named.begin(), row.named.end() - 1});
        return place == nullptr
                   ? Words{"There is no such text.", "Diesen Text gibt es nicht."}
                   : type_name(std::move(step), row.station, parts::text_in(*place, "id"), words, trimmed(said));
    }
    if (row.named.empty()) {
        return type_into(std::move(step), {.who = script, .empty = Typed::Empty::back, .back = {said, said}},
                         {.at = alone != nullptr ? script : Path{}}, words);
    }
    return type_text(std::move(step), row.named, words, {said, said});
}

Words Work::type_translation(std::string step, const std::string& key, std::string_view language,
                             const std::string& words) {
    const std::vector<std::string> languages = languages_of(document_);
    if (languages.empty() || language == languages.front() ||
        std::ranges::find(languages, language) == languages.end()) {
        return {"There is no such language.", "Diese Sprache gibt es hier nicht."};
    }
    OwnText own{.at = {campaign::text_file_name(language), key}};
    begin_typing(own.at);
    if (!typed_ && !keys_of_table(document_).contains(key)) {  // it has gone, perhaps just now with the field before
        return {"There is no such text.", "Diesen Text gibt es nicht."};
    }
    if (document_.find(own.at) == nullptr) {
        own.before = translate(document_, key, language, words);
        if (own.before.empty()) {
            return {};  // no version, and none is wanted
        }
    }
    // Left empty it is no version: the player reads the main language.
    Typed how{.who = own.at, .empty = Typed::Empty::none};
    return type_into(std::move(step), std::move(how), std::move(own), words);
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
    if (file.empty() || ec) {
        OPENMOO2_LOG_WARN("editor", "no folder for the table '{}': {}", log::path_str(file), ec.message());
        const std::string folder = path_to_text(file.parent_path());
        return Unexpected{Words{std::format("The folder of the tables cannot be made: {}. Is there a file with this "
                                            "name, or is the folder above it write-protected?",
                                            folder),
                                std::format("Der Ordner der Tabellen lässt sich nicht anlegen: {}. Gibt es dort eine "
                                            "Datei mit diesem Namen, oder ist der Ordner darüber schreibgeschützt?",
                                            folder)}};
    }
    if (campaign::is_link(file.parent_path()) || campaign::is_link(file)) {
        return Unexpected{
            Words{"The folder of the tables, or the table, is a link to somewhere else; nothing is "
                  "written there.",
                  "Der Ordner der Tabellen oder die Tabelle ist eine Verknüpfung zu einer anderen "
                  "Stelle; dort wird nichts geschrieben."}};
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
        if (Words fault = carry_out(std::move(step), std::move(taken->commands), {.words = std::move(taken->written)});
            !fault.empty()) {
            return Unexpected{std::move(fault)};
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
    if (finish_typing()) {
        return true;  // the step of the typing is gone already, and the one before it is another matter (#2786)
    }
    if (!document_.undo()) {
        return false;
    }
    renew();
    changed();
    return true;
}

bool Work::redo() {
    if (finish_typing()) {
        return true;
    }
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
    const std::filesystem::path root = campaigns_.empty() ? std::filesystem::path{} : work_folder(campaigns_);
    const auto no_folder = [&](const std::error_code& why) {
        OPENMOO2_LOG_WARN("editor", "no folder for the campaign in '{}': {}", log::path_str(root), why.message());
        const std::string where = path_to_text(root);
        return Words{std::format("The folder of the campaign cannot be made in {}. Is the disk full, or is that folder "
                                 "write-protected?",
                                 where),
                     std::format("Der Ordner der Kampagne lässt sich in {} nicht anlegen. Ist der Datenträger voll, "
                                 "oder ist dieser Ordner schreibgeschützt?",
                                 where)};
    };
    std::error_code ec;
    if (campaigns_.empty()) {
        return no_folder(ec);
    }
    std::filesystem::create_directories(root, ec);
    if (ec) {
        return no_folder(ec);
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
        // A name that still has a state belongs to a campaign whose folder was deleted: that stays what it was.
        const bool free = !std::filesystem::exists(Copies{copies_folder(campaigns_) / name}.state(), ec);
        if (free && std::filesystem::create_directory(folder, ec)) {
            break;
        }
        constexpr int kMostTries = 1000;
        if (ec || n == kMostTries) {
            return no_folder(ec);
        }
        taken.push_back(name);
    }
    storage_.emplace(Storage::for_new(folder, copies_folder(campaigns_) / folder.filename()));
    OPENMOO2_LOG_INFO("editor", "the campaign lies in {}", log::path_str(folder));
    return std::nullopt;
}

bool Work::save_now() {
    finish_typing();
    return store();
}

// What the storage has to tell goes to the page with everything else.
void Work::listen() {
    add_note(storage_->take_note());
}

void Work::add_note(const Words& said) {
    if (said.empty() || taken_back_.en.ends_with(said.en)) {
        return;
    }
    const std::string gap = taken_back_.empty() ? "" : " ";  // nobody has read the one before yet
    taken_back_ = {taken_back_.en + gap + said.en, taken_back_.de + gap + said.de};
}

bool Work::store() {
    finish_check();
    if (lamp_ == Lamp::untouched || lamp_ == Lamp::saved) {
        return true;
    }
    if (lamp_ == Lamp::outside) {
        return false;
    }
    waited_ = unsaved_ = 0;
    if (!storage_) {
        if (auto fault = make_folder()) {
            why_ = std::move(*fault);
            lamp_ = Lamp::not_saved;
            OPENMOO2_LOG_WARN("editor", "not saved: {}", why_.en);
            return false;
        }
    }
    SaveResult result = storage_->save(document_, now());
    listen();
    why_ = std::move(result.why);
    using State = SaveResult::State;
    lamp_ = result.state == State::saved     ? Lamp::saved
            : result.state == State::changed ? Lamp::outside
                                             : Lamp::not_saved;
    return result.state == State::saved || result.state == State::kept;
}

bool Work::rescue() {
    beside_ = {};
    if (save_now()) {
        return true;
    }
    if (lamp_ != Lamp::outside || !storage_) {
        return false;
    }
    const auto kept = storage_->keep_version(document_, now());
    why_ = kept ? Words{} : kept.error();
    beside_ = kept ? *kept : Words{};
    return kept.has_value();
}

void Work::tick(int milliseconds) {
    // Independent of the saving clock, also while another version waits outside.
    if (checking()) {
        if (milliseconds >= check_in_) {
            judge();
        } else {
            check_in_ -= milliseconds;
        }
    }
    if (lamp_ == Lamp::outside && storage_) {
        unsaved_ += milliseconds;
        if (unsaved_ >= kBeside && !(typed_ && said_so_far().empty())) {  // not while a field is empty, as below
            unsaved_ = 0;
            (void)storage_->keep_version(document_, now());  // why not stands in the log; it is tried again
            listen();
        }
        return;
    }
    if (lamp_ != Lamp::saving && lamp_ != Lamp::not_saved) {
        return;
    }
    waited_ += milliseconds;
    unsaved_ += milliseconds;
    const int wait = lamp_ == Lamp::not_saved ? kTryAgain : storage_ ? kSaveAfter : kFirstSaveAfter;
    // Somebody has just emptied the field to write something else there: if the program ended now, the words of before
    // would be gone (#2741). It is written when the field has words again, or when it is left.
    const bool emptied = typed_ && said_so_far().empty();
    // Who types on and on is not waited for longer than this.
    if ((waited_ >= wait || (unsaved_ >= kLongest && lamp_ == Lamp::saving)) && !emptied) {
        (void)store();
    }
}

void Work::look_outside() {
    if (!storage_ || lamp_ == Lamp::outside) {
        return;
    }
    if (storage_->changed_outside(document_)) {
        lamp_ = Lamp::outside;
    }
    listen();
}

std::optional<Choice> Work::question() {
    if (!storage_ || lamp_ != Lamp::outside) {
        return std::nullopt;
    }
    finish_typing();  // what is shown is what the answer counts for
    auto found = storage_->question(document_);
    listen();
    if (!found) {
        add_note(found.error());  // nothing is asked, and nothing is chosen
        return std::nullopt;
    }
    lamp_ = *found ? lamp_ : Lamp::saving;  // the other version is not there any more
    return std::move(*found);
}

Words Work::take_outside() {
    if (!storage_) {
        return {};
    }
    // What is done next begins with the files of the other one: it takes no step of before back. And Undo leads back to
    // the own version as it was meant: a text that was just emptied is none, or has its words again.
    finish_typing();
    const auto taken = storage_->take_outside(document_, now());
    listen();
    if (!taken) {
        return taken.error();
    }
    lamp_ = Lamp::saving;
    renew();
    (void)store();  // the state says the same from now on
    return {};
}

Words Work::keep_mine() {
    if (!storage_) {
        return {};
    }
    finish_typing();
    const auto theirs = storage_->keep_mine(document_);
    listen();
    if (!theirs) {
        return theirs.error();
    }
    lamp_ = Lamp::saving;
    return save_now() ? Words{} : why_;
}

}  // namespace openmoo2::editor
