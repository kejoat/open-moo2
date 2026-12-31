// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// An author who does anything at random on a small campaign, and somebody beside him who knows every text (#2738,
// #2750): the rule of docs/design/campaign-editor-steps.md section 3.17 from outside. What the walk knows stands in
// text_model.hpp: it reads the files itself, not with the editor's own functions, and it knows a text by the place
// where the player reads it.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/chart.hpp"
#include "openmoo2/editor/chart_edit.hpp"
#include "openmoo2/editor/copies.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/plan.hpp"
#include "openmoo2/editor/rule_edit.hpp"
#include "openmoo2/editor/rule_forms.hpp"
#include "openmoo2/editor/work.hpp"
#include "text_model.hpp"

namespace openmoo2::test {

// ---- the walk -------------------------------------------------------------------------------------------------------

class TextWalk {
public:
    // Every twentieth campaign has a file of texts that is nearly as large as one may be; its steps take longer.
    // `tell`: each step is said while it is done, for one that ends the program.
    explicit TextWalk(unsigned seed, bool tell = false)
        : random_(seed), root_(unique_root(std::format("text-walk-{}", seed))), large_(seed % 20 == 13), tell_(tell) {
        std::filesystem::remove_all(root_);
        begin();
    }
    ~TextWalk() {
        work_.reset();
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
    }
    TextWalk(const TextWalk&) = delete;
    TextWalk& operator=(const TextWalk&) = delete;
    TextWalk(TextWalk&&) = delete;
    TextWalk& operator=(TextWalk&&) = delete;

    // The first text that was taken, with the way that led there; "" = none in so many steps.
    std::string go(int steps) {
        constexpr int kFew = 30;
        for (int n = 0; n < (large_ ? std::min(steps, kFew) : steps) && fault_.empty(); ++n) {
            step();
            say_step();
        }
        if (fault_.empty()) {
            return {};
        }
        std::string out = fault_ + "\n";
        const std::size_t shown = std::min<std::size_t>(way_.size(), 30);
        for (std::size_t i = way_.size() - shown; i < way_.size(); ++i) {
            out += std::format("  {}. {}\n", i + 1, way_[i]);
        }
        return out;
    }
    [[nodiscard]] const std::map<std::string, int>& done() const noexcept { return done_; }

private:
    using Place = std::string;

    // The field that has the cursor, and what becomes of its text when it is left empty.
    struct Field {
        std::vector<Place> places{};
        std::string language{}, back{};  // kNone = no version any more
        bool blank = false, name_goes = false;
        std::optional<std::string> trimmed{};  // of a star's name: without the blanks at its ends
        Seen before{};                         // the first letter
    };
    // The texts after a step, and what may still become of them: a field that is left later belongs to the step.
    struct State {
        Seen seen{};
        Allowed then{};
        bool open = false;
    };
    struct Stopped : std::runtime_error {
        Stopped() : std::runtime_error("the program ends here") {}
    };

    // ---- chance ----
    std::size_t pick(std::size_t count) { return count == 0 ? 0 : random_() % count; }
    bool chance(int in) { return pick(static_cast<std::size_t>(in)) == 0; }
    std::string words() {
        constexpr std::array<std::string_view, 8> kSome{"Star", "Two words", "Three small words", "Umlaut \u00E4",
                                                        "a\nb", "=1+1",      "Go; stop, wait",    "\"quoted\""};
        if (chance(40)) {  // about as long as one may be
            return std::string(campaign::kMaxTextLength - 8 + pick(12), 'w') + std::to_string(++number_);
        }
        return std::format("{} {}", kSome[pick(kSome.size())], ++number_);
    }
    std::string short_words() { return std::format("Sun {}", ++number_); }

    // ---- the campaign: small, two languages, and everything a file by hand may have ----
    void begin() {
        using namespace editor;
        auto made = Work::begin("en", root_, static_cast<unsigned>(100 + pick(50)), made_up_look());
        if (!made) {
            fault_ = "no campaign";
            return;
        }
        Work& w = **made;
        const std::string first = w.add_station("a", StationKind::scene, "map").station;
        const std::string second = w.add_station("a", StationKind::scene, first).station;
        (void)w.add_station("a", StationKind::choice, second);
        (void)w.change_chart("p", [&](const ChartEdit& e) { return e.add_page(first); });
        Plan plan = w.plan();
        plan.tasks.push_back(*new_task(Card::settle, plan, w.galaxy(), false));
        plan.tasks.back().name = "Lantern";
        (void)w.change("s", plan);
        (void)w.begin_language("l", "de");
        if (chance(2)) {
            (void)w.change_rules("e", "map", [](const RuleEdit& e) { return e.add_event(EventCard::message); });
        }
        // Something the story remembers, and texts that name it: they follow when it is called otherwise.
        if (chance(2)) {
            (void)w.change_rules("f", "map", [](const RuleEdit& e) { return e.add_event(*effect_form("set_flag")); });
        }
        Document document = w.document();
        if (chance(8)) {
            first_saving(w);
            if (!fault_.empty()) {
                return;
            }
        }
        const auto change = [&](std::vector<Command> commands) {
            (void)document.change("by hand", std::move(commands));
        };
        const auto text = [](std::string_view file, std::string_view name, JsonValue value) {
            return set_value({std::string{file}, std::string{name}}, std::move(value));
        };
        JsonValue slip;
        slip.type = JsonValue::Type::array;
        slip.items.push_back(text_value("a slip"));
        // Some German is there already, and some that nobody shows.
        const Seen now = seen_in(document.files());
        for (const auto& [place, name] : now.names) {
            if (chance(2)) {
                const bool star = place.ends_with("/name");
                change({text("text/de.json", name, text_value(star ? short_words() : words()))});
            }
        }
        for (const char* name :
             {"map.message", "scene.3.title", "map.briefing.2", "title.2", "place.gate", "choice.answer_3"}) {
            if (chance(3)) {
                change({text("text/de.json", name, text_value("left over"))});
            }
        }
        if (const Ids secrets = ids_of(document, IdKind::variable, "map"); !secrets.empty()) {
            const std::string said = std::format("So many: {{counter:{}}}, {}", *secrets.begin(), ++number_);
            change({text("text/en.json", "map.briefing", text_value(said))});
            change({text("text/de.json", "scene.text", text_value("Nicht wenige: " + said))});
        }
        // Drafts that are called like a word of the file.
        for (const char* name : {"sequence", "choice", "victory", "map", "required", "human"}) {
            if (chance(4)) {
                change({text(chance(2) ? "text/de.json" : "text/en.json", name, text_value("My draft"))});
            }
        }
        // Places that share a text.
        std::vector<Path> named;
        for (const NamedPath& p : named_paths(document)) {
            named.push_back(p.path);
        }
        for (int n = 0; n < 5; ++n) {
            const Path &from = named[pick(named.size())], &to = named[pick(named.size())];
            const JsonValue* name = document.find(from);
            const auto* member = std::get_if<std::string>(&to.back());
            if (chance(2) && name != nullptr && name->is_string() && from != to && member != nullptr &&
                (*member != "name" || document.find({std::string{"text/en.json"}, name->string})->string.size() < 14)) {
                change({set_value(to, text_value(name->string))});
            }
        }
        // A guide whose two pages share a text that has a second one.
        if (chance(2)) {
            const JsonParseResult guide = parse_json(
                R"({ "steps": [{ "id": "one", "pages": [{ "text": "lead" }], "way": [{ "on": "galaxy-map" }] },
                              { "id": "two", "pages": [{ "text": "lead" }], "way": [{ "on": "galaxy-map" }] }] })");
            change(
                {set_value({std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{0}, std::string{"guide"}},
                           *guide.value),
                 text("text/en.json", "lead", text_value("Look")),
                 text("text/en.json", "lead.light", text_value("Light")),
                 text("text/de.json", "lead.light", text_value("Licht"))});
            // And a page that shows the second one by its name.
            const Path& page = named[pick(named.size())];
            const auto* member = std::get_if<std::string>(&page.back());
            if (chance(2) && member != nullptr && *member == "text") {
                change({set_value(page, text_value("lead.light"))});
            }
        }
        // A slip by hand: a list in the place of a text.
        for (const char* file : {"text/en.json", "text/de.json"}) {
            const Seen all = seen_in(document.files());
            auto at = all.names.begin();
            std::advance(at, static_cast<std::ptrdiff_t>(pick(all.names.size())));
            if (chance(3)) {
                change({text(file, at->second, slip)});
            }
        }
        if (chance(6)) {
            change({set_value({std::string{campaign::kScriptFile}}, text_value("local none = 1\n"))});
            if (chance(2)) {
                change({set_value({std::string{"campaign.json"}, std::string{"script"}},
                                  text_value(campaign::kScriptFile))});
            }
        }
        // A language without its file, a file that is no list of texts, one of a language the campaign does not offer.
        if (chance(8)) {
            change({erase_value({std::string{"text/de.json"}})});
        } else if (chance(12)) {
            change({set_value({std::string{"text/de.json"}}, slip)});
        }
        if (chance(8)) {
            JsonValue french;
            french.type = JsonValue::Type::object;
            for (const auto& [place, name] : seen_in(document.files()).names) {
                if (chance(3) && french.find(name) == nullptr) {
                    french.members.push_back({name, text_value("Bonjour")});
                }
            }
            french.members.push_back({"left.over", text_value("Au revoir")});
            change({set_value({std::string{"text/fr.json"}}, std::move(french))});
        }
        if (large_) {
            fill(document, chance(3) ? "text/de.json" : "text/en.json");
        }
        folder_ = work_folder(root_) / "walk";
        write(document.files());
        made->reset();
        open();
        note();
    }
    // Puts drafts into a file until only a few letters more have room.
    void fill(editor::Document& document, const std::string& file) {
        const std::size_t end = campaign::kMaxTextFile - 1 - pick(120);
        for (int n = 0;; ++n) {
            const std::size_t now = document.file_text(file).size();
            constexpr std::size_t kRound = 32;  // the name of the draft and what stands round it
            if (now == 0 || now + kRound >= end) {
                return;
            }
            const std::size_t room = std::min(end - now - kRound, campaign::kMaxTextLength);
            if (!document
                     .change("fill", {editor::set_value({file, std::format("draft.{}", n)},
                                                        editor::text_value(std::string(room, 'd')))})
                     .has_value()) {
                return;
            }
        }
    }
    // A new campaign is saved for the first time, and another program writes there in the same moment.
    void first_saving(editor::Work& w) {
        way_.push_back("saves a new campaign for the first time");
        const std::string noted = "\"noted\": \"By somebody else\"";
        std::filesystem::path file;
        if (chance(2)) {
            const editor::BeforeEachStep other{[&] {
                const auto folder = std::filesystem::directory_iterator(editor::work_folder(root_))->path();
                if (file.empty() && std::filesystem::exists(folder / "campaign.json")) {
                    file = folder / "text" / "en.json";
                    add_to(file, noted);
                }
            }};
            w.keep();
            (void)w.save_now();
            if (file.empty()) {
                fault_ = "the first saving: nobody could write there in that moment, so nothing was tried";
            }
        } else {
            way_.back() += ", and somebody is there before";
            std::size_t before = 1 + pick(3);
            const editor::BeforeEachStep other{[&] {
                if (--before != 0) {
                    return;
                }
                for (const auto& folder : std::filesystem::directory_iterator(editor::work_folder(root_))) {
                    const std::filesystem::path theirs = folder.path() / "text" / (chance(2) ? "de.json" : "en.json");
                    std::filesystem::create_directories(theirs.parent_path());
                    std::ofstream(theirs, std::ios::binary | std::ios::trunc) << "{ " + noted + " }";
                    file = theirs;
                }
            }};
            w.keep();
            (void)w.save_now();
        }
        w.tick(60'000);
        const auto written = campaign::read_folder(w.folder());
        if (!file.empty() && bytes_in(file).find(noted) == std::string::npos) {
            fault_ = "the first saving wrote over what somebody else has written";
        } else if (w.lamp() == editor::Work::Lamp::saved &&
                   (!written || seen_in(*written) != seen_in(w.document().files()))) {
            fault_ = "the first saving says saved, and the files say something else";
        }
        std::error_code ignored;
        std::filesystem::remove_all(editor::work_folder(root_), ignored);
    }
    static std::string bytes_in(const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    // Somebody writes one more text into a file with a text program; false = there is no list of texts.
    static bool add_to(const std::filesystem::path& file, const std::string& member) {
        std::string text = bytes_in(file);
        const std::size_t end = text.rfind('}');
        if (end == std::string::npos || text.find('"') == std::string::npos) {
            return false;
        }
        text.insert(end, "," + member);
        // In a full file nobody could open the campaign any more, and rightly so; written tidily it is a little longer
        // yet.
        constexpr std::size_t kTidy = 64;
        if (text.size() + kTidy > campaign::kMaxTextFile) {
            return false;
        }
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
        return true;
    }
    struct NamedPath {
        editor::Path path{};
        Place place{};
    };
    // Where campaign.json names a text, with the editor's kind of path.
    static std::vector<NamedPath> named_paths(const editor::Document& document) {
        const Seen all = seen_in(document.files());
        std::vector<NamedPath> out;
        const std::function<void(const JsonValue&, editor::Path&, const std::string&)> walk =
            [&](const JsonValue& v, editor::Path& at, const std::string& place) {
                if (v.is_string() && all.names.contains(place)) {
                    out.push_back({at, place});
                }
                for (std::size_t i = 0; i < v.items.size(); ++i) {
                    const std::string id = word_of(v.items[i], "id");
                    at.emplace_back(i);
                    walk(v.items[i], at, std::format("{}/{}", place, id.empty() ? std::to_string(i) : id));
                    at.pop_back();
                }
                for (const JsonMember& m : v.members) {
                    at.emplace_back(m.key);
                    walk(m.value, at, place.empty() ? m.key : place + "/" + m.key);
                    at.pop_back();
                }
            };
        editor::Path at{std::string{"campaign.json"}};
        walk(*document.find(at), at, "");
        return out;
    }
    [[nodiscard]] Place place_of(const editor::Path& path) const {
        for (const NamedPath& p : named_paths(work_->document())) {
            if (p.path == path) {
                return p.place;
            }
        }
        return {};
    }

    void write(const campaign::PackageFiles& files) const {
        for (const auto& [name, text] : files.files) {
            std::filesystem::create_directories((folder_ / name).parent_path());
            std::ofstream(folder_ / name, std::ios::binary | std::ios::trunc) << text;
        }
    }
    void open() {
        auto opened = editor::Work::open(folder_, root_, made_up_look());
        if (!opened) {
            fault_ = "not opened: " + opened.error().en;
            return;
        }
        work_ = std::move(*opened);
        now_ = seen_in(work_->document().files());
        disk_ = now_;
        pending_.reset();  // opening has finished it
        field_.reset();
        history_.clear();
    }
    [[nodiscard]] Seen on_disk() const {
        const auto files = campaign::read_folder(folder_);
        return files ? seen_in(*files) : Seen{};
    }
    // `edited`: the campaign has a step more, or the last one says something else now, so nothing can be done again.
    // Any other step (saving, waiting, KEEP MINE, one that was refused) leaves everything as it was, back and forth.
    void note(bool edited = true) {
        if (work_ == nullptr) {
            return;
        }
        steps_ = work_->document().steps();
        if (edited || steps_ >= history_.size()) {
            history_.resize(steps_ + 1);
            history_.back() = State{.seen = now_};
        }
    }

    // ---- looking after a step ----
    // What becomes of the open field when it is left.
    void leave(Allowed& allowed) {
        if (!field_) {
            return;
        }
        const Field field = *std::exchange(field_, std::nullopt);
        Allowed own;
        if (field.blank && field.name_goes) {
            own.goes = [places = field.places](const std::string& p) {
                return std::ranges::find(places, p) != places.end();
            };
            allowed.goes = [own = own.goes, before = allowed.goes](const std::string& p) {
                return own(p) || before(p);
            };
        }
        for (const Place& p : field.places) {
            if (field.blank) {
                own.becomes.emplace(std::pair{p, field.language}, field.back);
            } else if (field.trimmed) {
                own.becomes.emplace(std::pair{p, field.language}, as_json(*field.trimmed));
            }
        }
        allowed.becomes.insert(own.becomes.begin(), own.becomes.end());
        // It belongs to the step of the typing: Undo and Redo lead to that, never to the field as it stood open. In a
        // full file the words may have no room, and then the typing is taken back.
        std::optional<State>& state = history_[std::min(work_->document().steps(), history_.size() - 1)];
        state = large_ ? std::nullopt : std::optional{State{.seen = now_, .then = own, .open = true}};
        before_typing_ = large_ && field.blank ? std::optional{field.before} : std::nullopt;
    }
    void look(const std::string& what, const Allowed& allowed) {
        const Seen before = std::move(now_);
        now_ = seen_in(work_->document().files());
        const std::optional<Seen> back = std::exchange(before_typing_, std::nullopt);
        if (std::string fault = taken(before, now_, allowed); !fault.empty()) {
            Allowed without = allowed;
            without.becomes.clear();
            if (!back || !taken(*back, now_, without).empty()) {
                fault_ = std::format("{}: {}", what, fault);
            }
        }
        note(now_ != before || work_->document().steps() != steps_);
        look_at_disk(what);
    }
    void look_at_disk(const std::string& what) {
        // Somebody was stopped with a note of what was to come; whoever saves next finishes it, and only then it shows.
        if (pending_ && fault_.empty() && work_->lamp() != editor::Work::Lamp::saved && on_disk() == *pending_) {
            disk_ = *std::exchange(pending_, std::nullopt);
        }
        if (work_->lamp() != editor::Work::Lamp::saved || !fault_.empty() || outside_) {
            return;
        }
        disk_ = on_disk();
        if (disk_ != now_) {
            fault_ = std::format("{}: the lamp says saved, and the files say something else", what);
        } else if (field_ && field_->blank && field_->back != kAnything) {
            fault_ = std::format("{}: the open field is empty, and that was saved", what);
        }
    }
    // Words of the program that nobody has touched: they speak of the goals as they are.
    struct Automatic {
        Place begin{}, end{};
    };
    [[nodiscard]] Automatic automatic() const {
        if (!work_->has_map()) {
            return {};
        }
        const editor::Plan& plan = work_->plan();
        const editor::Path begin = editor::begin_named(work_->document(), plan.map),
                           end = editor::end_named(work_->document(), plan.map);
        return {!begin.empty() && plan.begin == editor::own_begin(plan) ? place_of(begin) : Place{},
                !end.empty() && plan.ends && plan.end == editor::own_end(plan) ? place_of(end) : Place{}};
    }
    // The rule of the editor is its last net: a step that runs into it was made wrong.
    void look_at_refusal(const std::string& what, const editor::Words& why) {
        if (fault_.empty() && why.en.find("would have been lost") != std::string::npos) {
            fault_ = std::format("{} ran into the rule: {}", what, why.en);
        }
    }
    // A step that is about something else than the open field. `act` says why it was refused, empty = it was done.
    // `goals`: it changes what is to be done on the map.
    void other(const std::string& what, Allowed allowed, const std::function<editor::Words()>& act,
               bool goals = false) {
        Allowed all = std::move(allowed);
        const auto wanted = std::exchange(all.becomes, {});
        leave(all);
        const auto of_field = all.becomes;
        for (const auto& [at, words] : wanted) {
            all.becomes[at] = words;
        }
        const Automatic own = goals ? automatic() : Automatic{};
        const editor::Words fault = act();
        refused_ = !fault.empty();
        way_.back() += refused_ ? " (refused: " + fault.en + ")" : "";
        if (refused_) {
            all.becomes = of_field;  // then nothing of what it was to do has come
        }
        look(what, all);
        look_at_refusal(what, fault);
        if (goals && !refused_ && fault_.empty()) {
            const Automatic now = automatic();
            const auto stays = [&](const Place& place) { return !place.empty() && now_.names.contains(place); };
            if ((stays(own.begin) && now.begin.empty()) || (stays(own.end) && now.end.empty())) {
                fault_ = std::format("{}: the program's words speak of the goals of before", what);
            }
        }
    }

    // ---- typing ----
    // The places that show the same text as this one.
    [[nodiscard]] std::vector<Place> sharing(const std::string& name) const {
        std::vector<Place> out;
        for (const auto& [place, other] : now_.names) {
            if (other == name) {
                out.push_back(place);
            }
        }
        return out;
    }
    [[nodiscard]] std::string said(const Place& place, const std::string& language) const {
        const auto part = now_.parts.find(place);
        if (part == now_.parts.end()) {
            return kNone;
        }
        const auto words = part->second.find(language);
        return words != part->second.end() ? words->second : kNone;
    }
    // One to three times something else in one field, letter by letter or at once; a third of it ends empty.
    void type(const std::string& what, const std::vector<Place>& places, const std::string& language, std::string back,
              bool star, const std::function<editor::Words(const std::string&)>& put, bool name_goes = false) {
        // Two pages cannot have the same field open: it is left on the one before.
        if (field_ && field_->language == language &&
            std::ranges::any_of(
                places, [&](const Place& p) { return std::ranges::find(field_->places, p) != field_->places.end(); }) &&
            !settled()) {
            return;
        }
        // The place of a star gets its name with the first letter.
        const bool adds = name_goes && !now_.names.contains(places.front());
        const bool damaged = std::ranges::any_of(places, [&](const Place& p) {
            const std::string json = said(p, language);
            return json != kNone && !is_text(json);
        });
        const std::string began = places.empty() ? kNone : said(places.front(), language);
        if (back == "began") {
            back = began != kNone && !is_blank(began) ? (star ? without_blanks(began) : began) : kAnything;
        }
        const std::size_t times = 1 + pick(3);
        bool first = true;
        for (std::size_t n = 0; n < times && fault_.empty(); ++n) {
            std::string now = star ? short_words() : words();
            now = chance(3) ? std::string(pick(2), ' ') : star && chance(3) ? now + " " : now;
            Allowed allowed;
            if (std::exchange(first, false)) {
                leave(allowed);
            }
            allowed.adds = adds;
            const editor::Words fault = put(now);
            if (fault.empty()) {
                for (const Place& p : places) {
                    allowed.becomes[{p, language}] = damaged ? said(p, language) : as_json(now);
                }
                // A translation that is none yet stays none without words.
                if (back == kNone && began == kNone && editor::trimmed(now).empty()) {
                    for (const Place& p : places) {
                        allowed.becomes[{p, language}] = kAnything;
                    }
                }
                const Seen before = field_ ? std::move(field_->before) : now_;
                field_ = Field{.places = places, .language = language, .back = back, .before = before};
                field_->blank = editor::trimmed(now).empty();
                field_->name_goes = name_goes;
                if (star && editor::trimmed(now) != now) {
                    field_->trimmed = editor::trimmed(now);
                }
                if (back == kNone && !name_goes && said_now(places.front(), language) == kNone) {
                    field_.reset();  // there was no translation, and there is none
                }
            } else {
                refused_ = true;
            }
            look(std::format("{} = {}{}", what, as_json(now), fault.empty() ? "" : " (refused: " + fault.en + ")"),
                 allowed);
            look_at_refusal(what, fault);
            way_.back() += std::format(" = {}{}", as_json(now), fault.empty() ? "" : " (refused: " + fault.en + ")");
            if (!fault.empty()) {
                return;
            }
        }
    }
    // A title of the campaign goes along with those of maps without one of their own.
    [[nodiscard]] std::vector<Place> titles_like(const Place& place) const {
        std::vector<Place> out;
        const auto name = now_.names.find(place);
        for (const Place& p : name != now_.names.end() ? sharing(name->second) : std::vector<Place>{}) {
            // "nodes/map_2/title": only a map has none of its own, an ending or a choice was named so by its author.
            constexpr std::size_t kNodes = 6, kTitle = 6;
            const bool of_station = p.starts_with("nodes/") && p.ends_with("/title") && std::ranges::count(p, '/') == 2;
            const auto kind =
                of_station ? now_.kinds.find(p.substr(kNodes, p.size() - kNodes - kTitle)) : now_.kinds.end();
            if (p == place || (kind != now_.kinds.end() && kind->second == "map")) {
                out.push_back(p);
            }
        }
        return out;
    }
    void type_a_row() {
        const editor::TextTable all = work_->text_table();
        if (all.rows.empty()) {
            return;
        }
        const editor::TextRow row = all.rows[pick(all.rows.size())];
        const Place place = row.named.empty() ? Place{} : place_of(row.named);
        way_.back() += std::format(" {} ({})", place.empty() ? row.key : place, row.key);
        const bool star = place.ends_with("/name");
        const std::vector<Place> places = place.empty()              ? sharing(row.key)
                                          : place == "package/title" ? titles_like(place)
                                                                     : std::vector<Place>{place};
        if (places.empty()) {
            return;  // only a script may show it: what no place shows is another matter
        }
        const bool title = place.ends_with("title");
        const std::string began = said(places.front(), now_.main);
        const std::string back = began == kNone || is_blank(began) ? (title ? kWords : kAnything) : "began";
        type("a row", places, now_.main, back, star, [&](const std::string& words) {
            const editor::TextTable now = work_->text_table();
            const auto same = std::ranges::find_if(now.rows, [&](const editor::TextRow& r) {
                return r.named == row.named && (!row.named.empty() || r.key == row.key);
            });
            return same != now.rows.end() ? work_->type_row("typing", *same, words) : editor::Words{"no row", "keine"};
        });
    }
    void type_a_translation() {
        // A name that goes with its field takes its text along: then there is nothing to translate.
        if (field_ && field_->blank && field_->name_goes && !settled()) {
            return;
        }
        const editor::TextTable all = work_->text_table();
        if (all.rows.empty() || all.other.empty()) {
            return;
        }
        const editor::TextRow row = all.rows[pick(all.rows.size())];
        way_.back() += std::format(" ({})", row.key);
        const std::vector<Place> places = sharing(row.key);
        if (places.empty()) {
            return;
        }
        type("a translation", places, all.other, kNone, row.star,
             [&](const std::string& words) { return work_->type_translation("typing", row.key, all.other, words); });
    }
    void type_in_the_guide() {
        using Text = editor::Work::Text;
        if (!work_->has_map()) {
            return;
        }
        const auto kind = static_cast<Text>(pick(3));
        const editor::Path named = kind == Text::begin ? editor::begin_named(work_->document(), work_->plan().map)
                                   : kind == Text::end ? editor::end_named(work_->document(), work_->plan().map)
                                                       : editor::Path{};
        const Place place = kind == Text::title ? "package/title" : named.empty() ? Place{} : place_of(named);
        if (place.empty()) {
            return;
        }
        way_.back() += " " + place;
        // A name that is left empty in the guide is asked for there; the words of the box come from the program.
        type("the guide", kind == Text::title ? titles_like(place) : std::vector<Place>{place}, now_.main,
             kind == Text::title ? kAnything : kWords, false,
             [&](const std::string& words) { return work_->type(kind, "typing", words); });
    }
    void type_on_the_chart() {
        const auto& stations = work_->chart().stations;
        if (stations.empty()) {
            return;
        }
        const editor::ChartStation station = stations[pick(stations.size())];
        const Place title = "nodes/" + station.id + "/title";
        way_.back() += " " + station.id;
        if (chance(2) && now_.names.contains(title)) {
            type("a title", {title}, now_.main, kWords, false,
                 [&](const std::string& words) { return work_->type_title("typing", station.id, words); });
            return;
        }
        const editor::ChartText page =
            editor::page_of(work_->document(), station, pick(std::max<std::size_t>(station.pages, 1)));
        const Place place = page.named.empty() ? Place{} : place_of(page.named);
        if (!place.empty()) {
            type("a page", {place}, now_.main, as_json("Own"), false, [&](const std::string& words) {
                return work_->type_text("typing", page.named, words, {"Own", "Eigen"});
            });
        }
    }
    void type_the_name_of_a_star() {
        const JsonValue* places = work_->document().find(
            {std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{0}, std::string{"places"}});
        if (places == nullptr || places->items.empty()) {
            return;
        }
        const std::string id = word_of(places->items[pick(places->items.size())], "id");
        const std::string map = work_->chart().stations.front().id;
        const Place place = std::format("nodes/{}/places/{}/name", map, id);
        way_.back() += " " + place;
        type(
            "a star", {place}, now_.main, kNone, true,
            [&](const std::string& words) { return work_->type_place("typing", map, id, words); }, true);
    }

    // ---- the rest of an author's day ----
    void change_the_chart() {
        using namespace editor;
        const auto& stations = work_->chart().stations;
        if (stations.empty()) {
            return;
        }
        const ChartStation s = stations[pick(stations.size())];
        const std::string here = "nodes/" + s.id + "/";
        const std::size_t what = pick(10);
        way_.back() += std::format(" {} {}", what, s.id);
        Allowed allowed;
        if (what == 0 && stations.size() < 14) {
            allowed.adds = true;
            other("a new station", allowed,
                  [&] { return work_->add_station("add", static_cast<StationKind>(pick(4)), s.id).fault; });
        } else if (what == 1 && stations.size() > 3) {
            allowed.goes = [here](const std::string& p) { return p.starts_with(here); };
            other("a station goes", allowed, [&] {
                return work_->change_chart("remove", [&](const ChartEdit& e) { return e.remove(s.id); }).fault;
            });
        } else if (what == 2) {
            allowed.adds = true;
            other("a page more", allowed, [&] {
                return work_->change_chart("page", [&](const ChartEdit& e) { return e.add_page(s.id); }).fault;
            });
        } else if (what == 3 && s.pages > 1) {
            const std::size_t gone = pick(s.pages);
            const std::string list = here + (s.kind == StationKind::ending ? "epilogue/" : "steps/");
            const auto number = [list](const std::string& p) -> std::optional<std::size_t> {
                const std::size_t end = p.find('/', list.size());
                return p.starts_with(list) && end != std::string::npos
                           ? std::optional{static_cast<std::size_t>(
                                 std::stoul(p.substr(list.size(), end - list.size())))}
                           : std::nullopt;
            };
            allowed.goes = [number, gone](const std::string& p) { return number(p) == gone; };
            allowed.moves = [number, gone, list](const std::string& p) {
                const auto n = number(p);
                return !n || *n < gone ? p
                       : *n == gone    ? std::string{"(gone)"}
                                       : std::format("{}{}{}", list, *n - 1, p.substr(p.find('/', list.size())));
            };
            other("a page goes", allowed, [&] {
                return work_->change_chart("page", [&](const ChartEdit& e) { return e.remove_page(s.id, gone); }).fault;
            });
        } else if (what == 4) {
            allowed.adds = true;
            other("an answer more", allowed, [&] {
                return work_->change_chart("answer", [&](const ChartEdit& e) { return e.add_answer(s.id); }).fault;
            });
        } else if (what == 5 && s.kind == StationKind::choice && s.ways.size() > 2) {
            allowed.goes = [here](const std::string& p) { return p.starts_with(here + "options/"); };
            const std::size_t gone = pick(s.ways.size());
            const std::size_t before = now_.names.size();
            other("an answer goes", allowed, [&] {
                return work_->change_chart("answer", [&](const ChartEdit& e) { return e.remove_answer(s.id, gone); })
                    .fault;
            });
            if (fault_.empty() && now_.names.size() + 2 < before) {
                fault_ = "more than one answer is gone";
            }
        } else if (what == 6) {
            other("the chart is put in order", allowed,
                  [&] { return work_->change_chart("order", [](const ChartEdit& e) { return e.arrange(); }).fault; });
        } else if (what == 7 && !s.ways.empty()) {
            const std::string to = stations[pick(stations.size())].id;
            const std::size_t way = pick(s.ways.size());
            other("a way leads elsewhere", allowed, [&] {
                return work_->change_chart("lead", [&](const ChartEdit& e) { return e.lead({s.id, way}, to); }).fault;
            });
        } else if (what == 8 && s.kind == StationKind::map) {  // the lamps say nothing, so no text may move (#2525)
            const bool designs = chance(2);
            ++done_["ships come along"];
            other("ships come along", allowed, [&] { return work_->toggle_fleet("fleet", s.id, designs).fault; });
        } else if (what == 9 && s.kind == StationKind::map) {  // nor does a leader the story keeps (#2543)
            const int leader = static_cast<int>(pick(4));
            ++done_["a leader is reserved"];
            other("a leader is reserved", allowed, [&] {
                return work_->change_chart("leader", [&](const ChartEdit& e) { return e.toggle_leader(s.id, leader); })
                    .fault;
            });
        }
    }
    // Victory or defeat: the words the program has put on the page follow, any other stay.
    void switch_an_ending() {
        using namespace editor;
        if (!settled()) {
            return;
        }
        std::vector<ChartStation> endings;
        std::ranges::copy_if(work_->chart().stations, std::back_inserter(endings),
                             [](const ChartStation& s) { return s.kind == StationKind::ending; });
        if (endings.empty()) {
            return;
        }
        const ChartStation s = endings[pick(endings.size())];
        way_.back() += " " + s.id;
        // What the program writes on such a page: one sentence for all, or one for each of the goals there were.
        const std::string general = as_json(own_page(StationKind::ending, s.victory).en);
        const auto of_program = [&](const std::string& json) {
            const JsonParseResult read = parse_json(json);
            if (json == general || !read.value || !read.value->is_string()) {
                return json == general;
            }
            std::string rest = read.value->string;
            for (std::size_t card = 0; card <= kCards; ++card) {
                Plan one;  // the last one has no goal: there is a sentence for that, too
                if (card < kCards) {
                    one.tasks.push_back({.card = static_cast<Card>(card)});
                }
                const std::string sentence = own_end(one);
                for (std::size_t at = rest.find(sentence); at != std::string::npos; at = rest.find(sentence)) {
                    rest.erase(at, sentence.size());
                }
            }
            return bare(rest).empty() && !bare(read.value->string).empty();
        };
        Allowed allowed;
        for (std::size_t n = 0; n < s.pages; ++n) {
            const Path named = page_of(work_->document(), s, n).named;
            const Place place = named.empty() ? Place{} : place_of(named);
            if (!place.empty() && of_program(said(place, now_.main))) {
                allowed.becomes[{place, now_.main}] = as_json(own_page(StationKind::ending, !s.victory).en);
            }
        }
        other("an ending turns", allowed, [&] {
            return work_->change_chart("turn", [&](const ChartEdit& e) { return e.set_victory(s.id, !s.victory); })
                .fault;
        });
    }
    editor::Words left() {
        work_->finish_typing();
        return {};
    }
    // The open field is left, so that what follows is about itself only.
    bool settled() {
        other("the field is left", {}, [this] { return left(); });
        return fault_.empty();
    }
    void change_an_event() {
        using namespace editor;
        if (!settled()) {
            return;
        }
        const std::string map = work_->chart().stations.front().id;
        (void)work_->show_map(map);  // the page of goals and events does that when it is opened
        const JsonValue* events = work_->document().find(
            {std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{0}, std::string{"triggers"}});
        Allowed allowed;
        if (events != nullptr && !events->items.empty() && chance(2)) {
            const std::size_t gone = pick(events->items.size());
            const std::string here = std::format("nodes/{}/triggers/{}/", map, word_of(events->items[gone], "id"));
            way_.back() += " removes " + here;
            allowed.goes = [here, map](const std::string& p) {
                return p.starts_with(here) || p.starts_with(std::format("nodes/{}/places/", map)) ||
                       p.starts_with(std::format("nodes/{}/designs/", map));
            };
            other(
                "an event goes", allowed,
                [&] {
                    return work_
                        ->change_rules("event", map,
                                       [&](const RuleEdit& e) { return e.remove({std::string{"triggers"}, gone}); })
                        .fault;
                },
                true);
            return;
        }
        allowed.adds = true;
        words_may_follow(allowed);
        if (chance(4)) {
            constexpr std::array<std::string_view, 3> kLeader{"give_leader", "allow", "forbid"};
            const Form* form = effect_form(kLeader[pick(kLeader.size())]);
            ++done_["a leader of the story"];
            other("a leader of the story", allowed, [&] {
                return work_->change_rules("event", map, [&](const RuleEdit& e) { return e.add_event(*form); }).fault;
            });
            return;
        }
        const auto card = static_cast<EventCard>(pick(5));
        other(
            "an event more", allowed,
            [&] {
                return work_->change_rules("event", map, [&](const RuleEdit& e) { return e.add_event(card); }).fault;
            },
            true);
    }
    // The name of a group of ships, of something to remember or of a result, letter by letter: the texts that name it
    // follow, and nothing else in them.
    void rename_something() {
        using namespace editor;
        if (!settled()) {
            return;
        }
        const std::string map = work_->chart().stations.front().id;
        constexpr std::array<IdKind, 3> kKinds{IdKind::group, IdKind::variable, IdKind::result};
        const IdKind kind = kKinds[pick(kKinds.size())];
        const Ids ids = ids_of(work_->document(), kind, map);
        if (ids.empty()) {
            return;
        }
        std::string now = *std::next(ids.begin(), static_cast<std::ptrdiff_t>(pick(ids.size())));
        way_.back() += " " + now;
        for (const char* said : {"The", "The blue", "The blue one", ""}) {
            if (!fault_.empty() || chance(3)) {
                continue;
            }
            const auto done = work_->type_id("a name", kind, map, now, said);
            Allowed allowed;
            if (done && kind == IdKind::variable) {  // the texts know only this kind of them
                allowed.renamed = {"{counter:" + now + "}", "{counter:" + *done + "}"};
            }
            way_.back() += done ? " = " + *done : " (refused: " + done.error().en + ")";
            look("a name", allowed);
            look_at_refusal("a name", done ? Words{} : done.error());
            now = done ? *done : now;
        }
        work_->finish_typing();
    }
    void begin_a_language() {
        const std::string language = chance(2) ? "fr" : "it";
        way_.back() += " " + language;
        other("another language", {}, [&] { return work_->begin_language("a language", language).fault; });
    }
    // What nobody has touched in the words of a map goes along with its goals.
    void words_may_follow(Allowed& allowed) const {
        if (!work_->has_map()) {
            return;
        }
        const editor::Plan& plan = work_->plan();
        const auto free = [&](const editor::Path& named, const std::string& words, const std::string& own) {
            if (!named.empty() && words == own) {
                allowed.becomes[{place_of(named), now_.main}] = kWords;
            }
        };
        free(editor::begin_named(work_->document(), plan.map), plan.begin, editor::own_begin(plan));
        free(editor::end_named(work_->document(), plan.map), plan.end, editor::own_end(plan));
    }
    void change_the_plan() {
        using namespace editor;
        if (!work_->has_map()) {
            return;
        }
        if (!settled()) {
            return;
        }
        Plan plan = work_->plan();
        const std::string map = "nodes/" + plan.map + "/";
        const std::size_t what = pick(6);
        way_.back() += std::format(" {}", what);
        Allowed allowed;
        allowed.adds = true;
        words_may_follow(allowed);
        if (what == 0) {
            plan.race = static_cast<int>(pick(13));
            if (std::ranges::any_of(plan.rivals, [&](const Rival& r) { return r.race == plan.race; })) {
                return;
            }
        } else if (what == 1) {
            plan.seed += 7;
        } else if (what == 2 && plan.tasks.size() < kMostTasks) {
            if (auto task = new_task(Card::settle, plan, work_->galaxy(), false)) {
                task->name = short_words();
                plan.tasks.push_back(std::move(*task));
            }
        } else if (what == 3 && plan.tasks.size() > 1) {
            plan.tasks.erase(plan.tasks.begin() + static_cast<std::ptrdiff_t>(pick(plan.tasks.size())));
            allowed.goes = [map](const std::string& p) { return p.starts_with(map + "places/"); };
        } else if (what == 4) {
            const std::vector<Place> titles = titles_like("package/title");
            if (!titles.empty() && !is_text(said("package/title", now_.main))) {
                return;
            }
            plan.title = words();
            for (const Place& p : titles) {
                allowed.becomes[{p, now_.main}] = as_json(plan.title);
            }
        } else if (what == 5) {
            plan.size = static_cast<int>(pick(3));
        }
        other("the plan", allowed, [&] { return work_->change("plan", plan); }, true);
    }
    void repair() {
        std::vector<editor::Point> all;
        std::ranges::copy_if(work_->points(), std::back_inserter(all),
                             [](const editor::Point& p) { return p.repair != editor::Point::Repair::none; });
        if (all.empty()) {
            return;
        }
        const editor::Point point = all[pick(all.size())];
        const std::string here = "nodes/" + point.station + "/";
        way_.back() += std::format(" {} ({})", point.button.en, point.text.en);
        Allowed allowed;
        allowed.adds = true;
        allowed.loose = [here](const std::string& p) { return p.starts_with(here) || p == "package/title"; };
        allowed.goes = [here](const std::string& p) { return p.starts_with(here); };
        if (point.repair == editor::Point::Repair::blank) {
            for (const auto& [place, versions] : now_.parts) {
                for (const auto& [language, words] : versions) {
                    if (now_.names.at(place) == point.text_key && point.file == std::format("text/{}.json", language)) {
                        allowed.becomes[{place, language}] = without_blanks(words);
                    }
                }
            }
        }
        if (field_ && field_->blank && field_->name_goes) {  // the repair may give the star a name again
            field_->back = kAnything;
        }
        other("a repair", allowed, [&] { return work_->repair("repair", point).fault; });
    }
    void tell_a_story() {
        if (!settled()) {
            return;
        }
        Allowed allowed;
        allowed.adds = true;
        allowed.goes = [](const std::string& p) { return p.starts_with("nodes/"); };
        // Its stations have names that others had before: only the first map and the ending stay what they are.
        const auto& stations = work_->chart().stations;
        const auto first = std::ranges::find_if(
            stations, [this](const editor::ChartStation& s) { return work_->plan_of(s.id) != nullptr; });
        const std::string map = first != stations.end() ? first->id : std::string{};
        const Seen before = now_;
        Allowed all = allowed;
        leave(all);
        const auto did = work_->tell_story("story", static_cast<editor::Story>(pick(editor::kStories)));
        now_ = seen_in(work_->document().files());
        way_.back() += did.fault.empty() ? "" : " (refused: " + did.fault.en + ")";
        look_at_refusal("a story", did.fault);
        if (const std::string slip = slip_taken(before, now_); fault_.empty() && !slip.empty()) {
            fault_ = "a story: " + slip;
        }
        for (const auto& [place, versions] : before.parts) {
            const bool stays = !place.starts_with("nodes/") ||
                               (!map.empty() && place.starts_with("nodes/" + map + "/") && !place.ends_with("/title"));
            const auto found = now_.parts.find(place);
            for (const auto& [language, words] : versions) {
                const bool same = found != now_.parts.end() && found->second.contains(language) &&
                                  found->second.at(language) == words;
                if (stays && !same && !all.becomes.contains({place, language}) &&
                    !(language == now_.main && place.starts_with("nodes/"))) {
                    fault_ = std::format("a story: {} in {} was {}", place, language, words);
                }
            }
        }
        for (const auto& [name, versions] : before.left) {
            if (const auto found = now_.left.find(name); found == now_.left.end() || found->second != versions) {
                fault_ = std::format("a story: the text {} that no place shows is another", name);
            }
        }
        note(did.fault.empty());
        look_at_disk("a story");
    }

    // ---- back and forth ----
    void undo(bool forth) {
        const std::size_t steps = work_->document().steps();
        if (forth ? steps + 1 >= history_.size() : steps == 0) {
            return;
        }
        const std::string what = forth ? "redo" : "undo";
        Allowed ignored;
        leave(ignored);  // whatever was open is finished in its own step, and that is the state it leads back to
        before_typing_.reset();
        if (!(forth ? work_->redo() : work_->undo())) {
            fault_ = large_ ? "" : std::format("{} from step {} of {} does nothing", what, steps, history_.size() - 1);
            now_ = seen_in(work_->document().files());
            note();
            return;
        }
        now_ = seen_in(work_->document().files());
        const std::size_t now = work_->document().steps();
        steps_ = now;
        if (now < history_.size() && history_[now]) {
            const State& state = *history_[now];
            const std::string fault = taken(state.seen, now_, state.then);
            if (!fault.empty() || (!state.open && now_ != state.seen)) {
                fault_ = std::format("{} does not lead to the state of step {}: {}", what, now, fault);
            }
        }
        look_at_disk(what);
    }

    // ---- the disk, and somebody else on it ----
    void time_passes() {
        const Seen before = now_;
        work_->tick(static_cast<int>(400 + pick(6000)));
        look("time passes", {});
        if (now_ != before && fault_.empty()) {
            fault_ = "time passes: a text is another";
        }
    }
    void save() {
        other("saved at once", {}, [&] {
            (void)work_->save_now();
            return editor::Words{};
        });
    }
    // Something that writes, and the program ends before one of its steps on the disk. False = it was through before.
    bool cut_off(const std::function<void()>& act) {
        std::size_t steps = 1 + pick(14);
        try {
            const editor::BeforeEachStep stop{[&steps] {
                if (--steps == 0) {
                    throw Stopped{};
                }
            }};
            act();
        } catch (const Stopped&) {
            return true;
        }
        return false;
    }
    void the_program_ends() {
        // By a fault, without a word: what was saved last is there, and no text is empty that was only being typed.
        const Seen there = on_disk();
        if (there != disk_) {
            fault_ = "the program ended: the files are not what was saved last";
            return;
        }
        const bool saving = chance(2);
        const bool cut = saving && cut_off([this] { (void)work_->save_now(); });
        const Seen meant = seen_in(work_->document().files());
        const bool saved = saving && !cut && work_->lamp() == editor::Work::Lamp::saved;
        way_.back() += cut ? ", in the middle of saving" : saved ? ", after it has saved" : "";
        // Whoever opens the campaign finishes what was noted, also that of somebody else who was stopped before.
        const auto pending = editor::Copies{editor::copies_folder(root_) / folder_.filename()}.unfinished();
        const bool others = pending.has_value() || pending_.has_value();
        const Seen noted = pending ? seen_in(pending->after) : pending_.value_or(there);
        work_.reset();
        open();
        if (fault_.empty() && now_ != meant && now_ != there && now_ != noted) {
            fault_ = "the program ended while it saved: neither the old state nor the new one is there";
        } else if (fault_.empty() && saved && now_ != meant && !(others && now_ == noted)) {
            fault_ = "the program ended after it had saved: the new state is not there";
        }
        note();
    }
    // Whether one of the copies has such a state.
    [[nodiscard]] bool kept(const std::function<bool(const Seen&)>& is) const {
        const editor::Copies copies{editor::copies_folder(root_) / folder_.filename()};
        return std::ranges::any_of(copies.list(), [&](const editor::Copy& c) {
            const auto files = editor::Copies::read(c);
            return files.has_value() && is(seen_in(*files));
        });
    }
    void somebody_else() {
        using namespace editor;
        auto other_work = Work::open(folder_, root_, made_up_look());
        if (!other_work) {
            fault_ = "the other one cannot open it: " + other_work.error().en;
            return;
        }
        Work& theirs = **other_work;
        write_something(theirs);
        const Seen meant = seen_in(theirs.document().files());
        if (chance(4)) {
            both_close(theirs, meant);
            return;
        }
        const bool cut = chance(3) && cut_off([&theirs] { (void)theirs.save_now(); });
        if (cut) {
            way_.back() += ", who is stopped while saving";
            other_work->reset();
            go_on_after_a_cut(meant);
            return;
        }
        if (!theirs.save_now()) {
            return;
        }
        other_work->reset();
        const Seen there = on_disk();
        if (there == disk_) {
            return;
        }
        somebody_has_written(there);
    }
    // The files are those of somebody else now, whole.
    void somebody_has_written(const Seen& there) {
        using editor::Work;
        pending_.reset();
        const Seen before = std::exchange(disk_, there);
        go_on_beside();
        if (!fault_.empty()) {
            return;
        }
        work_->look_outside();
        if (work_->lamp() != Work::Lamp::outside) {
            fault_ = "somebody else has written, and nobody notices: " + taken(before, there, {}) + " / " +
                     taken(there, before, {});
            return;
        }
        take_or_keep([&](const Seen& s) { return s == there; });
    }
    // One to three texts of somebody else.
    void write_something(editor::Work& theirs) {
        using namespace editor;
        const TextTable rows = theirs.text_table();
        for (std::size_t n = 0; n < 1 + pick(3); ++n) {
            const TextRow& row = rows.rows[pick(rows.rows.size())];
            const std::string words = row.star ? short_words() : this->words();
            if (chance(2)) {
                (void)theirs.type_translation("theirs", row.key, rows.other, words);
            } else if (!row.named.empty()) {
                const TextTable now = theirs.text_table();
                const auto same = std::ranges::find(now.rows, row.named, &TextRow::named);
                (void)theirs.type_row("theirs", same != now.rows.end() ? *same : row, words);
            }
            theirs.finish_typing();
        }
    }
    // The own one goes on before anybody has noticed, or not.
    void go_on_beside() {
        if (chance(2)) {
            outside_ = true;
            type_a_row();
            outside_ = false;
        }
    }
    // Somebody was stopped while saving `meant`. Nobody may go on with half of it, and it must not get lost.
    void go_on_after_a_cut(const Seen& meant) {
        using Lamp = editor::Work::Lamp;
        const Seen before = disk_;
        // Before its first step on the campaign nothing of it was there, and nobody was told that it is saved.
        const auto note = editor::Copies{editor::copies_folder(root_) / folder_.filename()}.unfinished();
        const bool noted = note && seen_in(note->after) == meant;
        const Seen found = on_disk();
        if (!noted && pending_ && found == *pending_) {
            // This one has finished what another one before it was stopped at, and got no further: that is there,
            // whole.
            somebody_has_written(found);
            return;
        }
        if (meant == before || (found == before && !noted)) {
            return;
        }
        go_on_beside();
        if (!fault_.empty()) {
            return;
        }
        work_->look_outside();
        if (work_->lamp() != Lamp::outside) {  // nothing shows yet: the own one saves, if it has anything
            if (work_->lamp() == Lamp::saved || work_->lamp() == Lamp::untouched) {
                pending_ = meant;
                return;
            }
            Allowed left;
            leave(left);
            (void)work_->save_now();
            look("saved beside a saving that was cut off", left);
            if (!fault_.empty()) {
                return;
            }
        }
        const auto is_meant = [&](const Seen& s) { return s == meant; };
        if (work_->lamp() == Lamp::outside) {
            take_or_keep([&](const Seen& s) { return s == meant || (s == before && kept(is_meant)); }, is_meant);
        } else if (work_->lamp() == Lamp::saved && now_ != meant && !kept(is_meant)) {
            fault_ = "what somebody was saving when the program was stopped is gone";
        }
    }
    // Two programs with different versions close in the same second, after a third one has changed a file.
    void both_close(editor::Work& theirs, const Seen& meant) {
        way_.back() += ", and both close";
        go_on_beside();
        if (!fault_.empty() ||
            !add_to(folder_ / "text" / "en.json", std::format("\"noted.{}\": \"Noted\"", ++number_))) {
            return;
        }
        work_->look_outside();
        theirs.look_outside();
        work_->finish_typing();
        const Seen own = seen_in(work_->document().files());
        std::thread second;
        std::atomic<bool> begun{false}, done{false};
        std::size_t steps = 1 + pick(10);
        const std::thread::id here = std::this_thread::get_id();
        const auto close_theirs = [&] {
            begun = true;
            second = std::thread([&] {
                (void)theirs.rescue();
                done = true;
            });
        };
        {
            const editor::BeforeEachStep then{[&] {
                if (std::this_thread::get_id() != here || begun || --steps != 0) {
                    return;
                }
                close_theirs();
                for (int n = 0; n < 60 && !done; ++n) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
            }};
            (void)work_->rescue();
            if (!begun) {
                close_theirs();
            }
            second.join();
        }
        if (!kept([&](const Seen& s) { return s == own; }) || !kept([&](const Seen& s) { return s == meant; })) {
            fault_ = "two programs closed in the same second, and one of the versions is not among the copies";
            return;
        }
        work_.reset();
        open();
        note();
    }
    // `there` = what may stand on the page after TAKE IT; `kept_of_them` = what has to be among the copies after KEEP
    // MINE.
    void take_or_keep(const std::function<bool(const Seen&)>& there,
                      const std::function<bool(const Seen&)>& kept_of_them = {}) {
        using namespace editor;
        const Seen own = now_;
        Allowed left;
        leave(left);
        const std::size_t steps = work_->document().steps();
        const bool take = chance(2);
        way_.back() += take ? " TAKE IT" : " KEEP MINE";
        const Words fault = take ? work_->take_outside() : work_->keep_mine();
        way_.back() += fault.empty() ? "" : " (refused: " + fault.en + ")";
        now_ = seen_in(work_->document().files());
        const auto is_own = [&](const Seen& s) { return taken(own, s, left).empty(); };
        if (!take || !fault.empty()) {  // the own version stays, with all that can be undone and done again
            if (!is_own(now_)) {
                fault_ = way_.back() + ": " + taken(own, now_, left);
            } else if (fault.empty() && !kept(kept_of_them ? kept_of_them : there)) {
                fault_ = "KEEP MINE: the other version is not among the copies";
            }
            note(now_ != own || work_->document().steps() != steps);
            look_at_disk("KEEP MINE");
            return;
        }
        disk_ = on_disk();
        if (disk_ != now_) {
            fault_ = "TAKE IT: the files are not what the page has taken";
        } else if (!there(now_)) {
            fault_ = "TAKE IT: the page has something else than the files of the other one";
        } else if (!kept(is_own)) {
            fault_ = "TAKE IT: the own version is not among the copies";
        }
        note(work_->document().steps() != steps);
        // One step back leads to the own version, and to nothing else; what was before it is there as well.
        if (fault_.empty() && work_->document().steps() == steps + 1) {
            const Seen theirs = now_;
            const bool back = work_->undo();
            const Seen mine = seen_in(work_->document().files());
            if (!back || work_->document().steps() != steps || !is_own(mine)) {
                fault_ = "TAKE IT and undo: " + taken(own, mine, left);
            } else if (!work_->redo() || seen_in(work_->document().files()) != theirs) {
                fault_ = "TAKE IT, undo and redo: that is not what was taken";
            }
        }
        look_at_disk("TAKE IT");
    }

    // ---- a translator ----
    void a_table() {
        using namespace editor;
        Allowed left;
        leave(left);
        const auto written = work_->write_table("de", chance(2));
        look("a table goes out", left);
        if (!written || !fault_.empty()) {
            way_.back() += written ? "" : " (refused: " + written.error().en + ")";
            return;
        }
        const TextTable rows = work_->text_table("de");
        const bool foreign = chance(4), nameless = chance(4), changed = chance(4), column = !chance(5);
        std::string text =
            std::format("key;{};{}de\r\n",
                        nameless ? "where" : std::format("\"where ({}, en)\"", foreign ? "own.other" : rows.campaign),
                        column ? "en;" : "");
        std::map<std::string, std::string> brings;
        const auto cell = [](std::string words) {
            std::string out{'"'};
            for (const char c : words) {
                out += c == '"' ? std::string{"\"\""} : std::string{c};
            }
            return out + '"';
        };
        for (const TextRow& row : rows.rows) {
            if (chance(3) || sharing(row.key).empty()) {  // what no place shows is a matter of the script
                continue;
            }
            const std::string fresh = chance(4) ? std::string{} : row.star ? short_words() : words();
            // A program that runs a formula gets an apostrophe in front; that one belongs to the table.
            const auto guarded = [](const std::string& w) { return w.starts_with('=') ? "'" + w : w; };
            text += std::format("{};x;{}{}\r\n", cell(row.key),
                                column ? cell(changed ? "another original" : guarded(row.words)) + ";" : std::string{},
                                cell(guarded(fresh)));
            brings[row.key] = fresh;
        }
        std::ofstream(*written, std::ios::binary | std::ios::trunc) << text;
        for (const bool again : {false, true}) {
            const bool over = again && chance(2);
            // In a file with something else than texts nothing is taken.
            bool damaged = now_.odd.contains("text/de.json");
            for (const auto& [name, versions] : now_.texts) {
                damaged = damaged || (versions.contains("de") && !is_text(versions.at("de")));
            }
            Allowed allowed;
            for (const auto& [name, fresh] : brings) {
                for (const Place& p : damaged || fresh.empty() ? std::vector<Place>{} : sharing(name)) {
                    const std::string was = said(p, "de");
                    const bool there = was != kNone && !is_blank(was);
                    const bool ours = !foreign && !nameless && column && !changed;
                    allowed.becomes[{p, "de"}] = !there || ours || over ? as_json(fresh) : was;
                }
            }
            const auto read = work_->take_table("table", over);
            way_.back() +=
                std::format("; read{}{}", over ? " once more" : "",
                            read ? std::format(" {} texts, {} asked, {} left", read->texts, read->asked, read->left)
                                 : " (refused: " + read.error().en + ")");
            if (!read || read->left > 0) {  // refused as a whole, or some lines: then nothing or less has come
                for (auto& [at, words] : allowed.becomes) {
                    const std::string was = said(at.first, "de"), is = said_now(at.first, "de");
                    words = is == was ? was : words;
                }
            }
            look("a table comes back", allowed);
            if (!fault_.empty()) {
                return;
            }
        }
        // What the translator has sent is kept when the next table is written.
        const auto next = work_->write_table("de", false);
        bool kept = !next.has_value();
        for (const auto& entry : std::filesystem::directory_iterator(written->parent_path())) {
            std::ifstream in(entry.path(), std::ios::binary);
            kept = kept || std::string{std::istreambuf_iterator<char>(in), {}} == text;
        }
        if (!kept) {
            fault_ = "a table: what the translator has sent is gone";
        }
        look("a table goes out again", {});
    }
    [[nodiscard]] std::string said_now(const Place& place, const std::string& language) const {
        const Seen now = seen_in(work_->document().files());
        const auto part = now.parts.find(place);
        return part != now.parts.end() && part->second.contains(language) ? part->second.at(language) : kNone;
    }

    // ---- one step ----
    void say_step() const {
        if (tell_ && !way_.empty()) {
            std::fprintf(stderr, "%zu. %s\n", way_.size(), way_.back().c_str());
            std::fflush(stderr);
        }
    }
    void step() {
        struct Kind {
            const char* name;
            int weight;
            std::function<void()> act;
        };
        const std::array<Kind, 20> kinds{{{"types in the table", 10, [this] { type_a_row(); }},
                                          {"translates", 10, [this] { type_a_translation(); }},
                                          {"types in the guide", 6, [this] { type_in_the_guide(); }},
                                          {"types on the chart", 6, [this] { type_on_the_chart(); }},
                                          {"names a star", 5, [this] { type_the_name_of_a_star(); }},
                                          {"leaves the field", 5, [this] { (void)settled(); }},
                                          {"changes the chart", 7, [this] { change_the_chart(); }},
                                          {"switches an ending", 3, [this] { switch_an_ending(); }},
                                          {"changes an event", 5, [this] { change_an_event(); }},
                                          {"renames something", 2, [this] { rename_something(); }},
                                          {"begins a language", 1, [this] { begin_a_language(); }},
                                          {"changes the plan", 5, [this] { change_the_plan(); }},
                                          {"repairs", 3, [this] { repair(); }},
                                          {"undoes", 8, [this] { undo(false); }},
                                          {"does again", 5, [this] { undo(true); }},
                                          {"waits", 9, [this] { time_passes(); }},
                                          {"saves", 4, [this] { save(); }},
                                          {"loses the program", 2, [this] { the_program_ends(); }},
                                          {"is not alone", 4, [this] { somebody_else(); }},
                                          {"sends a table", 3, [this] { a_table(); }}}};
        if (chance(150)) {
            way_.push_back("tells a story");
            ++done_["tells a story"];
            tell_a_story();
            return;
        }
        int all = 0;
        for (const Kind& k : kinds) {
            all += k.weight;
        }
        int at = static_cast<int>(pick(static_cast<std::size_t>(all)));
        for (const Kind& k : kinds) {
            at -= k.weight;
            if (at < 0) {
                way_.push_back(k.name);
                ++done_[k.name];
                refused_ = false;
                say_step();
                k.act();
                return;
            }
        }
    }

    std::mt19937 random_;
    std::filesystem::path root_, folder_{};
    bool large_ = false, tell_ = false;
    std::unique_ptr<editor::Work> work_{};
    Seen now_{}, disk_{};
    std::optional<Seen> pending_{};  // noted by somebody who was stopped before the first file was changed
    std::vector<std::optional<State>> history_{};  // by the number of steps that can be undone; none = not known
    std::size_t steps_ = 0;                        // as many as there were when it was noted last
    std::optional<Field> field_{};
    std::optional<Seen> before_typing_{};  // of a field that has just been left: its words may have had no room
    std::vector<std::string> way_{};
    std::map<std::string, int> done_{};
    std::string fault_{};
    int number_ = 0;
    bool refused_ = false;
    bool outside_ = false;  // somebody else has written, and nobody has looked yet
};

}  // namespace openmoo2::test
