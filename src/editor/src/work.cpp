// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/work.hpp"

#include <algorithm>
#include <format>
#include <system_error>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/plain_words.hpp"

namespace openmoo2::editor {
namespace {

constexpr int kSaveAfter = 1000;       // milliseconds without a change
constexpr int kFirstSaveAfter = 3000;  // the folder gets the name of the campaign: its title is typed to the end first
constexpr int kTryAgain = 5000;        // after a fault
constexpr int kSearch = 12;            // galaxies looked at for a fair one
constexpr std::size_t kKeptGalaxies = 8;
constexpr int kFirstRace = 5, kFirstRival = 10;

// What decides about the galaxy: the size, the seed and the races in their order.
std::string galaxy_mark(const Plan& plan) {
    std::string out = std::format("{} {} {}", plan.seed, plan.size, plan.race);
    for (const Rival& r : plan.rivals) {
        out += std::format(" {}", r.race);
    }
    return out;
}

}  // namespace

std::filesystem::path work_folder(const std::filesystem::path& campaigns) {
    return campaigns / "work";
}
std::filesystem::path copies_folder(const std::filesystem::path& campaigns) {
    return campaigns / "copies";
}

// ---- opening ----

Expected<std::unique_ptr<Work>, std::string> Work::begin(std::string_view language, std::filesystem::path campaigns,
                                                         std::uint32_t seed, Look look) {
    Plan plan;
    plan.language = language;
    plan.title = own_title(language);
    plan.race = kFirstRace;
    plan.rivals.push_back({.id = "rival", .race = kFirstRival});
    GalaxyFacts facts;
    for (int n = 0; n < kSearch; ++n) {
        plan.seed = seed + static_cast<std::uint32_t>(n);
        auto made = look(plan);
        if (!made) {
            return Unexpected<std::string>{made.error()};
        }
        facts = std::move(*made);
        if (fair_galaxy(facts)) {
            break;
        }
    }
    plan.fingerprint = facts.fingerprint;
    if (auto first = new_task(Card::hold, plan, facts, language == "de")) {
        plan.tasks.push_back(std::move(*first));
    }
    plan.begin = own_begin(plan);
    plan.end = own_end(plan);
    // The time makes the id: nobody sees it, and two campaigns never have the same.
    std::string id = "own." + now().text();
    std::ranges::replace_if(id, [](char c) { return c == ' ' || c == ':'; }, '-');
    auto document = new_document(plan, id);
    if (!document) {
        return Unexpected<std::string>{document.error()};
    }
    std::unique_ptr<Work> out{new Work(std::move(*document), std::move(campaigns), std::move(look))};
    out->facts_ = std::move(facts);
    out->made_.emplace_back(galaxy_mark(plan), out->facts_);
    if (!out->renew()) {
        return Unexpected<std::string>{std::string{"the new campaign has another shape than the guide expects"}};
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
    auto plan = read_plan(opened->document);
    if (!plan) {
        return Unexpected<Words>{plan.error()};
    }
    std::unique_ptr<Work> out{new Work(std::move(opened->document), std::move(campaigns), std::move(look))};
    out->storage_.emplace(std::move(opened->storage));
    out->lamp_ = Lamp::saved;
    auto facts = out->galaxy_of(*plan);
    if (!facts) {
        return Unexpected<Words>{{facts.error(), facts.error()}};
    }
    out->facts_ = std::move(*facts);
    (void)out->renew();
    OPENMOO2_LOG_INFO("editor", "opened {}", log::path_str(folder));
    return out;
}

// ---- changing ----

Expected<GalaxyFacts, std::string> Work::galaxy_of(const Plan& plan) {
    const std::string mark = galaxy_mark(plan);
    if (const auto found = std::ranges::find(made_, mark, &std::pair<std::string, GalaxyFacts>::first);
        found != made_.end()) {
        return found->second;
    }
    auto facts = look_(plan);
    if (facts) {
        if (made_.size() >= kKeptGalaxies) {
            made_.erase(made_.begin());
        }
        made_.emplace_back(mark, *facts);
    }
    return facts;
}

bool Work::renew() {
    auto plan = read_plan(document_);
    if (!plan) {
        return false;
    }
    if (galaxy_mark(*plan) != galaxy_mark(plan_)) {
        if (auto facts = galaxy_of(*plan)) {
            facts_ = std::move(*facts);
        } else {
            OPENMOO2_LOG_WARN("editor", "no galaxy: {}", facts.error());
        }
    }
    plan_ = std::move(*plan);
    judge();
    return true;
}

// The guide's own checks know a repair, so they go first; what the game itself refuses stops the start in any case.
void Work::judge() {
    advice_ = advice_for(plan_, facts_);
    if (advice_.kind == Advice::Kind::stop) {
        return;
    }
    const std::vector<Finding> found = document_.check();
    const auto tell = [&](bool warning, Advice::Kind kind) {
        const auto first = std::ranges::find_if(found, [&](const Finding& f) {
            // A blank behind a star's name goes when the field is left: the next word may follow.
            const bool only_blank = f.problem.fault == campaign::Fault::star_name && !f.problem.values.empty() &&
                                    campaign::star_name_fault(trimmed(f.problem.values.front())).empty();
            return f.problem.warning == warning && !only_blank;
        });
        if (first == found.end()) {
            return false;
        }
        advice_ = {.kind = kind, .text = {plain_words(first->problem, false), plain_words(first->problem, true)}};
        return true;
    };
    if (!tell(false, Advice::Kind::stop) && advice_.kind == Advice::Kind::fine) {
        (void)tell(true, Advice::Kind::look);
    }
}

void Work::changed() {
    waited_ = 0;
    rescued_ = false;
    if (lamp_ != Lamp::outside) {
        lamp_ = Lamp::saving;
    }
}

std::string Work::set_field(std::string step, const Task& value, FieldKind field) {
    // The step before is taken back when it was about the same field, so this one leads from where it began.
    if (same_field_ == std::pair{value.id, field} && document_.undo()) {
        (void)renew();
        changed();  // the files hold the value before, also when nothing is different in the end
    }
    Plan to = plan_;
    const auto task = std::ranges::find(to.tasks, value.id, &Task::id);
    if (task == to.tasks.end()) {
        return "there is no such goal";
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
    std::string fault = change(std::move(step), std::move(to));
    // Back at the value it had at first: there is no step to go on with.
    same_field_ = fault.empty() && document_.steps() > steps ? std::pair{value.id, field}
                                                             : std::pair{std::string{}, FieldKind::none};
    return fault;
}

std::string Work::change(std::string step, Plan to) {
    same_field_ = {};
    document_.finish_typing();
    GalaxyFacts facts = facts_;
    if (galaxy_mark(to) != galaxy_mark(plan_)) {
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
    if (to.end == plan_.end && plan_.end == own_end(plan_)) {
        to.end = own_end(to);
    }
    const std::size_t steps = document_.steps();
    if (const auto done = change_plan(document_, std::move(step), to); !done) {
        OPENMOO2_LOG_WARN("editor", "refused: {}", done.error());
        return done.error();
    }
    if (document_.steps() == steps && plan_ == to) {
        return {};  // nothing was different
    }
    facts_ = std::move(facts);
    (void)renew();
    changed();
    return {};
}

std::string Work::type(Text text, std::string step, const std::string& words, std::string_view place) {
    same_field_ = {};
    Path at = text == Text::title   ? title_path(document_)
              : text == Text::begin ? begin_path(document_)
              : text == Text::end   ? end_path(document_)
                                    : name_path(document_, place);
    if (at.empty()) {
        return "there is no such text";
    }
    if (const auto done = document_.type(std::move(step), std::move(at), text_value(words)); !done) {
        return done.error();
    }
    (void)renew();
    changed();
    return {};
}

void Work::finish_typing() {
    same_field_ = {};
    // Blanks at the ends of a star's name are no part of it; taking them off belongs to the typing.
    for (const Task& t : std::vector<Task>{plan_.tasks}) {
        if (const std::string name = trimmed(t.name); t.card == Card::settle && !name.empty() && name != t.name) {
            (void)document_.type("the name of a star", name_path(document_, t.place), text_value(name));
            (void)renew();
            changed();
        }
    }
    document_.finish_typing();
    if (!plan_.begin.empty() && !plan_.end.empty()) {
        return;
    }
    const bool german = plan_.language == "de";
    Plan filled = plan_;
    filled.begin = plan_.begin.empty() ? own_begin(plan_) : plan_.begin;
    filled.end = plan_.end.empty() ? own_end(plan_) : plan_.end;
    (void)change(german ? "Text des Programms" : "text of the program", std::move(filled));
}

std::string Work::another_galaxy(std::string step, std::uint32_t seed) {
    const std::uint32_t left = plan_.seed;
    Plan to = plan_;
    to.seed = seed;
    std::string fault = change(std::move(step), std::move(to));
    if (fault.empty() && left != seed) {
        seeds_.push_back(left);
    }
    return fault;
}

std::string Work::galaxy_before(std::string step) {
    if (seeds_.empty()) {
        return {};
    }
    Plan to = plan_;
    to.seed = seeds_.back();
    std::string fault = change(std::move(step), std::move(to));
    if (fault.empty()) {
        seeds_.pop_back();
    }
    return fault;
}

bool Work::undo() {
    same_field_ = {};
    document_.finish_typing();
    if (!document_.undo()) {
        return false;
    }
    if (!renew()) {  // back to a state from outside that the guide cannot show: stay here
        (void)document_.redo();
        (void)renew();
        return false;
    }
    changed();
    return true;
}

bool Work::redo() {
    same_field_ = {};
    document_.finish_typing();
    if (!document_.redo()) {
        return false;
    }
    if (!renew()) {
        (void)document_.undo();
        (void)renew();
        return false;
    }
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
    std::vector<std::string> taken;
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
            why_ = {kept.error(), kept.error()};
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

std::string Work::take_outside() {
    if (!storage_) {
        return {};
    }
    const bool german = plan_.language == "de";
    if (const auto taken = storage_->take_outside(document_, now()); !taken) {
        return taken.error();
    }
    lamp_ = Lamp::saved;
    if (!renew()) {
        // The guide cannot show what is there now: the campaign stays as it was, and the other one is in the copies.
        (void)document_.undo();
        (void)renew();
        changed();
        return german ? "Was dort steht, kann der Assistent nicht zeigen. Deine Fassung bleibt; die andere liegt bei "
                        "den Kopien."
                      : "The guide cannot show what is there. Yours stays; the other one is with the copies.";
    }
    return {};
}

std::string Work::keep_mine() {
    if (!storage_) {
        return {};
    }
    if (const auto kept = storage_->keep_mine(now()); !kept) {
        return kept.error();
    }
    lamp_ = Lamp::saving;
    return save_now() ? std::string{} : why_.en;
}

}  // namespace openmoo2::editor
