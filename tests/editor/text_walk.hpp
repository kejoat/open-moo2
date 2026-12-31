// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// An author who does anything at random on a small campaign, and somebody beside him who knows every text (#2738): the
// rule of docs/design/campaign-editor-steps.md section 3.17 from outside. What the walk knows it reads from the files
// itself, not with the editor's own functions, and it knows a text by the place where the player reads it.
#include <algorithm>
#include <array>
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
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/chart.hpp"
#include "openmoo2/editor/chart_edit.hpp"
#include "openmoo2/editor/copies.hpp"
#include "openmoo2/editor/plan.hpp"
#include "openmoo2/editor/rule_edit.hpp"
#include "openmoo2/editor/rule_forms.hpp"
#include "openmoo2/editor/work.hpp"

namespace openmoo2::test {

// ---- what the files say ---------------------------------------------------------------------------------------------

// By language what stands there, as JSON: "\"Hello\"", "[\"a slip\"]"; a language that has nothing is not there.
using Versions = std::map<std::string, std::string>;
struct Seen {
    std::map<std::string, Versions> parts{};     // by the place in the story: "nodes/map/briefing/pages/0/text"
    std::map<std::string, Versions> left{};      // by its name: a text that no place shows
    std::map<std::string, std::string> names{};  // of the text of each place
    std::string main{};                          // the first language
    friend bool operator==(const Seen& a, const Seen& b) { return a.parts == b.parts && a.left == b.left; }
};

// A value on one line, for the messages.
inline std::string json_of(const JsonValue& v) {
    std::string out = write_json(v);
    while (out.ends_with('\n')) {
        out.pop_back();
    }
    return out;
}
inline std::string id_in(const JsonValue& v) {
    const JsonValue* id = v.is_object() ? v.find("id") : nullptr;
    return id != nullptr && id->is_string() ? id->string : std::string{};
}

inline void places_in(const JsonValue& v, const std::string& at, std::map<std::string, std::string>& out) {
    for (std::size_t i = 0; i < v.items.size(); ++i) {
        const std::string id = id_in(v.items[i]);
        places_in(v.items[i], std::format("{}/{}", at, id.empty() ? std::to_string(i) : id), out);
    }
    for (const JsonMember& m : v.members) {
        constexpr std::array<std::string_view, 6> kTexts{"title", "summary", "ruler", "text", "name", "needs_text"};
        const std::string here = at.empty() ? m.key : at + "/" + m.key;
        if (here == "package/authors" || (here == "player/ruler" && m.value.string == "ask")) {
            continue;
        }
        if (m.value.is_string() && std::ranges::find(kTexts, m.key) != kTexts.end()) {
            out[here] = m.value.string;
        } else {
            places_in(m.value, here, out);
        }
    }
}

inline Seen seen_in(const campaign::PackageFiles& files) {
    Seen out;
    std::map<std::string, Versions> texts;  // by name
    for (const auto& [name, text] : files.files) {
        const JsonParseResult read = name.ends_with(".json") ? parse_json(text) : JsonParseResult{};
        if (!read.value) {
            continue;
        }
        if (name == "campaign.json") {
            places_in(*read.value, "", out.names);
            const JsonValue* package = read.value->find("package");
            const JsonValue* main = package != nullptr ? package->find("default_language") : nullptr;
            out.main = main != nullptr ? main->string : std::string{};
        } else if (name.starts_with("text/")) {
            for (const JsonMember& m : read.value->members) {
                texts[m.key][name.substr(5, name.size() - 10)] = json_of(m.value);
            }
        }
    }
    std::set<std::string> shown;
    // A page of a guide has a second text for a player who has the places marked with light.
    std::map<std::string, std::string> light;
    for (const auto& [place, name] : out.names) {
        if (place.find("/guide/") != std::string::npos && texts.contains(name + ".light")) {
            light[place + ".light"] = name + ".light";
        }
    }
    out.names.merge(light);
    for (const auto& [place, name] : out.names) {
        out.parts[place] = texts.contains(name) ? texts[name] : Versions{};
        shown.insert(name);
    }
    for (const auto& [name, versions] : texts) {
        if (!shown.contains(name)) {
            out.left[name] = versions;
        }
    }
    return out;
}

inline std::string as_json(std::string_view words) {
    return json_of(editor::text_value(words));
}
inline bool is_blank(const std::string& json) {
    const JsonParseResult read = parse_json(json);
    return read.value && read.value->is_string() && editor::trimmed(read.value->string).empty();
}
inline bool is_text(const std::string& json) {
    return json.starts_with('"');
}
// Blanks at the ends are no part of a star's name.
inline std::string without_blanks(const std::string& json) {
    const JsonParseResult read = parse_json(json);
    return read.value && read.value->is_string() ? as_json(editor::trimmed(read.value->string)) : json;
}

// ---- what a step may do ---------------------------------------------------------------------------------------------

inline const std::string kNone{}, kWords{"*"}, kAnything{"?"};  // nothing stands there; some words; whatever

struct Allowed {
    std::map<std::pair<std::string, std::string>, std::string> becomes{};  // place and language: what stands there then
    std::function<bool(const std::string& place)> goes = [](const std::string&) { return false; };
    std::function<bool(const std::string& place)> loose = goes;  // its words in the first language are the program's
    std::function<std::string(const std::string& place)> moves = [](const std::string& p) { return p; };
    bool adds = false;
};

inline bool fits(const std::string& wanted, const std::string& now) {
    return wanted == kAnything || (wanted == kWords ? is_text(now) && !is_blank(now) : wanted == now);
}

// Why the step from one state to the other has taken a text that nobody asked for; "" = it has not.
inline std::string taken(const Seen& before, const Seen& now, const Allowed& allowed) {
    const auto at = [](const Versions& v, const std::string& language) {
        const auto found = v.find(language);
        return found != v.end() ? found->second : kNone;
    };
    // Something else than a text that another part still shows is not lost when this one gets words of its own.
    const auto still_shown = [&](const std::string& language, const std::string& words) {
        return std::ranges::any_of(now.parts, [&](const auto& part) { return at(part.second, language) == words; });
    };
    std::set<std::string> known;
    std::vector<Versions> gone;
    for (const auto& [old, versions] : before.parts) {
        const std::string place = allowed.moves(old);
        const auto found = now.parts.find(place);
        if (found == now.parts.end()) {
            if (!allowed.goes(old)) {
                return std::format("{} is gone", old);
            }
            gone.push_back(versions);
            continue;
        }
        known.insert(place);
        std::set<std::string> languages;
        for (const Versions* v : {&versions, &found->second}) {
            for (const auto& [language, words] : *v) {
                languages.insert(language);
            }
        }
        for (const std::string& language : languages) {
            const std::string was = at(versions, language), is = at(found->second, language);
            const auto wanted = allowed.becomes.find({old, language});
            const bool right = wanted != allowed.becomes.end()
                                   ? fits(wanted->second, is)
                                   : was == is || (language == now.main && allowed.loose(old) && is_text(is) &&
                                                   (is_text(was) || still_shown(language, was)));
            if (!right) {
                return std::format("{} in {}: {} became {}{}", old, language, was, is,
                                   wanted != allowed.becomes.end() ? ", wanted " + wanted->second : std::string{});
            }
        }
    }
    for (const auto& [place, versions] : now.parts) {
        if (known.contains(place)) {
            continue;
        }
        if (!allowed.adds) {
            return std::format("{} is new", place);
        }
        // What stands behind a part that went moves up in its list: it is no new one.
        if (std::ranges::find(gone, versions) != gone.end()) {
            continue;
        }
        for (const auto& [language, words] : versions) {
            if (language != now.main) {
                return std::format("the new {} speaks {}: {}", place, language, words);
            }
        }
    }
    for (const auto& [name, versions] : before.left) {
        const auto found = now.left.find(name);
        if (found == now.left.end() || found->second != versions) {
            return std::format("the text {} that no place shows was {}", name,
                               found == now.left.end() ? "taken" : "changed");
        }
    }
    return {};
}

// ---- the walk -------------------------------------------------------------------------------------------------------

class TextWalk {
public:
    explicit TextWalk(unsigned seed) : random_(seed), root_(unique_root(std::format("text-walk-{}", seed))) {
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
        for (int n = 0; n < steps && fault_.empty(); ++n) {
            step();
        }
        if (fault_.empty()) {
            return {};
        }
        std::string out = fault_ + "\n";
        const std::size_t shown = std::min<std::size_t>(way_.size(), 12);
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
    };

    // ---- chance ----
    std::size_t pick(std::size_t count) { return count == 0 ? 0 : random_() % count; }
    bool chance(int in) { return pick(static_cast<std::size_t>(in)) == 0; }
    std::string words() {
        constexpr std::array<std::string_view, 8> kSome{"Star", "Two words", "Three small words", "Umlaut \u00E4",
                                                        "a\nb", "=1+1",      "Go; stop, wait",    "\"quoted\""};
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
        Document document = w.document();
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
        // Places that share a text.
        std::vector<Path> named;
        for (const NamedPath& p : named_paths(document)) {
            named.push_back(p.path);
        }
        for (int n = 0; n < 3; ++n) {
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
        folder_ = work_folder(root_) / "walk";
        write(document.files());
        made->reset();
        open();
        note();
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
                    const std::string id = id_in(v.items[i]);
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
        field_.reset();
        history_.clear();
    }
    [[nodiscard]] Seen on_disk() const {
        const auto files = campaign::read_folder(folder_);
        return files ? seen_in(*files) : Seen{};
    }
    void note() {
        history_.resize(work_->document().steps() + 1);
        history_.back() = now_;
    }

    // ---- looking after a step ----
    // What becomes of the open field when it is left.
    void leave(Allowed& allowed) {
        if (!field_) {
            return;
        }
        const Field field = *std::exchange(field_, std::nullopt);
        // What becomes of it belongs to the step of the typing, and nobody sees that state before the next one.
        history_[std::min(work_->document().steps(), history_.size() - 1)].reset();
        if (field.blank && field.name_goes) {
            allowed.goes = [places = field.places, before = allowed.goes](const std::string& p) {
                return std::ranges::find(places, p) != places.end() || before(p);
            };
        }
        for (const Place& p : field.places) {
            if (field.blank) {
                allowed.becomes.emplace(std::pair{p, field.language}, field.back);
            } else if (field.trimmed) {
                allowed.becomes.emplace(std::pair{p, field.language}, as_json(*field.trimmed));
            }
        }
    }
    void look(const std::string& what, const Allowed& allowed, bool new_history = true) {
        const Seen before = std::move(now_);
        now_ = seen_in(work_->document().files());
        if (std::string fault = taken(before, now_, allowed); !fault.empty()) {
            fault_ = std::format("{}: {}", what, fault);
        }
        if (new_history) {
            note();
        }
        look_at_disk(what);
    }
    void look_at_disk(const std::string& what) {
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
    // A step that is about something else than the open field.
    void other(const std::string& what, Allowed allowed, const std::function<void()>& act) {
        Allowed all = std::move(allowed);
        const auto wanted = all.becomes;
        leave(all);
        for (const auto& [at, words] : wanted) {
            all.becomes[at] = words;
        }
        act();
        look(what, all);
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
                field_ = Field{.places = places, .language = language, .back = back};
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
            way_.back() += std::format(" = {}{}", as_json(now), fault.empty() ? "" : " (refused)");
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
            if (p == place || (p.starts_with("nodes/") && p.ends_with("/title") && std::ranges::count(p, '/') == 2)) {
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
        const std::string id = id_in(places->items[pick(places->items.size())]);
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
        const std::size_t what = pick(8);
        way_.back() += std::format(" {} {}", what, s.id);
        Allowed allowed;
        if (what == 0 && stations.size() < 14) {
            allowed.adds = true;
            other("a new station", allowed,
                  [&] { (void)work_->add_station("add", static_cast<StationKind>(pick(4)), s.id); });
        } else if (what == 1 && stations.size() > 3) {
            allowed.goes = [here](const std::string& p) { return p.starts_with(here); };
            other("a station goes", allowed,
                  [&] { (void)work_->change_chart("remove", [&](const ChartEdit& e) { return e.remove(s.id); }); });
        } else if (what == 2) {
            allowed.adds = true;
            other("a page more", allowed,
                  [&] { (void)work_->change_chart("page", [&](const ChartEdit& e) { return e.add_page(s.id); }); });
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
                const auto did =
                    work_->change_chart("page", [&](const ChartEdit& e) { return e.remove_page(s.id, gone); });
                refused_ = !did.fault.empty();
            });
        } else if (what == 4) {
            allowed.adds = true;
            other("an answer more", allowed,
                  [&] { (void)work_->change_chart("answer", [&](const ChartEdit& e) { return e.add_answer(s.id); }); });
        } else if (what == 5 && s.kind == StationKind::choice && s.ways.size() > 2) {
            allowed.goes = [here](const std::string& p) { return p.starts_with(here + "options/"); };
            const std::size_t gone = pick(s.ways.size());
            const std::size_t before = now_.names.size();
            other("an answer goes", allowed, [&] {
                (void)work_->change_chart("answer", [&](const ChartEdit& e) { return e.remove_answer(s.id, gone); });
            });
            if (fault_.empty() && now_.names.size() + 2 < before) {
                fault_ = "more than one answer is gone";
            }
        } else if (what == 6 && s.kind == StationKind::map) {  // the lamps say nothing, so no text may move (#2525)
            const bool designs = chance(2);
            ++done_["ships come along"];
            other("ships come along", allowed, [&] { (void)work_->toggle_fleet("fleet", s.id, designs); });
        } else if (what == 7 && s.kind == StationKind::map) {  // nor does a leader the story keeps (#2543)
            const int leader = static_cast<int>(pick(4));
            ++done_["a leader is reserved"];
            other("a leader is reserved", allowed, [&] {
                (void)work_->change_chart("leader", [&](const ChartEdit& e) { return e.toggle_leader(s.id, leader); });
            });
        }
    }
    // The open field is left, so that what follows is about itself only.
    bool settled() {
        other("the field is left", {}, [this] { work_->finish_typing(); });
        return fault_.empty();
    }
    void change_an_event() {
        using namespace editor;
        if (!settled()) {
            return;
        }
        const std::string map = work_->chart().stations.front().id;
        const JsonValue* events = work_->document().find(
            {std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{0}, std::string{"triggers"}});
        Allowed allowed;
        if (events != nullptr && !events->items.empty() && chance(2)) {
            const std::size_t gone = pick(events->items.size());
            const std::string here = std::format("nodes/{}/triggers/{}/", map, id_in(events->items[gone]));
            way_.back() += " removes " + here;
            allowed.goes = [here, map](const std::string& p) {
                return p.starts_with(here) || p.starts_with(std::format("nodes/{}/places/", map)) ||
                       p.starts_with(std::format("nodes/{}/designs/", map));
            };
            other("an event goes", allowed, [&] {
                (void)work_->change_rules("event", map,
                                          [&](const RuleEdit& e) { return e.remove({std::string{"triggers"}, gone}); });
            });
            return;
        }
        allowed.adds = true;
        words_may_follow(allowed);
        if (chance(4)) {
            constexpr std::array<std::string_view, 3> kLeader{"give_leader", "allow", "forbid"};
            const Form* form = effect_form(kLeader[pick(kLeader.size())]);
            ++done_["a leader of the story"];
            other("a leader of the story", allowed, [&] {
                (void)work_->change_rules("event", map, [&](const RuleEdit& e) { return e.add_event(*form); });
            });
            return;
        }
        other("an event more", allowed, [&] {
            (void)work_->change_rules("event", map,
                                      [&](const RuleEdit& e) { return e.add_event(static_cast<EventCard>(pick(5))); });
        });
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
        other("the plan", allowed, [&] { refused_ = !work_->change("plan", plan).empty(); });
        if (refused_) {
            way_.back() += " (refused)";
        }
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
        other("a repair", allowed, [&] { (void)work_->repair("repair", point); });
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
        note();
        look_at_disk("a story");
    }

    // ---- back and forth ----
    void undo(bool forth) {
        const std::size_t steps = work_->document().steps();
        if (forth ? steps + 1 >= history_.size() : steps == 0) {
            return;
        }
        if (std::exchange(field_, std::nullopt)) {  // whatever was open is finished in its own step
            history_[steps].reset();
        }
        if (!(forth ? work_->redo() : work_->undo())) {
            return;
        }
        now_ = seen_in(work_->document().files());
        const std::size_t now = work_->document().steps();
        if (now < history_.size() && history_[now] && now_ != *history_[now]) {
            Allowed nothing;
            fault_ = std::format("{} does not lead to the state of step {}: {}", forth ? "redo" : "undo", now,
                                 taken(*history_[now], now_, nothing));
        }
        look_at_disk(forth ? "redo" : "undo");
    }

    // ---- the disk, and somebody else on it ----
    void time_passes() {
        const Seen before = now_;
        work_->tick(static_cast<int>(400 + pick(6000)));
        look("time passes", {}, false);
        if (now_ != before && fault_.empty()) {
            fault_ = "time passes: a text is another";
        }
    }
    void save() {
        other("saved at once", {}, [&] { (void)work_->save_now(); });
    }
    void the_program_ends() {
        // By a fault, without a word: what was saved last is there, and no text is empty that was only being typed.
        const Seen there = on_disk();
        if (there != disk_) {
            fault_ = "the program ended: the files are not what was saved last";
            return;
        }
        work_.reset();
        open();
        note();
    }
    void somebody_else() {
        using namespace editor;
        auto other_work = Work::open(folder_, root_, made_up_look());
        if (!other_work) {
            fault_ = "the other one cannot open it: " + other_work.error().en;
            return;
        }
        Work& theirs = **other_work;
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
        if (!theirs.save_now()) {
            return;
        }
        const Seen there = on_disk();
        other_work->reset();
        if (there == disk_) {
            return;
        }
        disk_ = there;
        if (chance(2)) {  // the own one goes on before anybody notices
            outside_ = true;
            type_a_row();
            outside_ = false;
            if (!fault_.empty()) {
                return;
            }
        }
        work_->look_outside();
        if (work_->lamp() != Work::Lamp::outside) {
            fault_ = "somebody else has written, and nobody notices";
            return;
        }
        const Seen own = now_;
        Allowed left;
        leave(left);
        const auto kept = [&](const std::function<bool(const Seen&)>& is) {
            const Copies copies{copies_folder(root_) / folder_.filename()};
            return std::ranges::any_of(copies.list(), [&](const Copy& c) {
                const auto files = Copies::read(c);
                return files.has_value() && is(seen_in(*files));
            });
        };
        const bool take = chance(2);
        way_.back() += take ? " TAKE IT" : " KEEP MINE";
        if (const Words fault = take ? work_->take_outside() : work_->keep_mine(); !fault.empty()) {
            way_.back() += " (refused: " + fault.en + ")";
            now_ = seen_in(work_->document().files());
            note();
            return;
        }
        now_ = seen_in(work_->document().files());
        const auto is_own = [&](const Seen& s) { return taken(own, s, left).empty(); };
        if (take) {
            if (now_ != there) {
                fault_ = "TAKE IT: the files say something else than the page";
            } else if (!kept(is_own)) {
                fault_ = "TAKE IT: the own version is not among the copies";
            } else if (const std::size_t steps = work_->document().steps(); steps > 0 && work_->undo()) {
                const Seen back = seen_in(work_->document().files());
                if (work_->document().steps() + 1 == steps && !is_own(back) && back != there) {
                    fault_ = "TAKE IT and undo: " + taken(own, back, left);
                }
                (void)work_->redo();
                now_ = seen_in(work_->document().files());
            }
        } else if (const std::string fault = taken(own, now_, left); !fault.empty()) {
            fault_ = "KEEP MINE: " + fault;
        } else if (!kept([&](const Seen& s) { return s == there; })) {
            fault_ = "KEEP MINE: the other version is not among the copies";
        }
        history_.assign(work_->document().steps() + 1, std::nullopt);
        history_.back() = now_;
        look_at_disk(take ? "TAKE IT" : "KEEP MINE");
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
            bool damaged = false;
            for (const auto* list : {&now_.parts, &now_.left}) {
                for (const auto& [place, versions] : *list) {
                    damaged = damaged || (versions.contains("de") && !is_text(versions.at("de")));
                }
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
    void step() {
        struct Kind {
            const char* name;
            int weight;
            std::function<void()> act;
        };
        const std::array<Kind, 17> kinds{
            {{"types in the table", 10, [this] { type_a_row(); }},
             {"translates", 10, [this] { type_a_translation(); }},
             {"types in the guide", 6, [this] { type_in_the_guide(); }},
             {"types on the chart", 6, [this] { type_on_the_chart(); }},
             {"names a star", 5, [this] { type_the_name_of_a_star(); }},
             {"leaves the field", 5, [this] { other("the field is left", {}, [this] { work_->finish_typing(); }); }},
             {"changes the chart", 7, [this] { change_the_chart(); }},
             {"changes an event", 5, [this] { change_an_event(); }},
             {"changes the plan", 5, [this] { change_the_plan(); }},
             {"repairs", 3, [this] { repair(); }},
             {"undoes", 8, [this] { undo(false); }},
             {"does again", 5, [this] { undo(true); }},
             {"waits", 9, [this] { time_passes(); }},
             {"saves", 4, [this] { save(); }},
             {"loses the program", 2, [this] { the_program_ends(); }},
             {"is not alone", 3, [this] { somebody_else(); }},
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
                k.act();
                return;
            }
        }
    }

    std::mt19937 random_;
    std::filesystem::path root_, folder_{};
    std::unique_ptr<editor::Work> work_{};
    Seen now_{}, disk_{};
    std::vector<std::optional<Seen>> history_{};  // by the number of steps that can be undone; none = not known
    std::optional<Field> field_{};
    std::vector<std::string> way_{};
    std::map<std::string, int> done_{};
    std::string fault_{};
    int number_ = 0;
    bool refused_ = false;
    bool outside_ = false;  // somebody else has written, and nobody has looked yet
};

}  // namespace openmoo2::test
