// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which texts a campaign has, and which of them a step may touch (#2738, #2750): the rule of
// docs/design/campaign-editor-steps.md section 3.17 from outside. It reads the files itself and asks no function of the
// editor what is right: a mistake that both made would never be seen.
#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::test {

// ---- what the files say ---------------------------------------------------------------------------------------------

// By language what stands there, as JSON: "\"Hello\"", "[\"a slip\"]"; a language that has nothing is not there.
using Versions = std::map<std::string, std::string>;
struct Seen {
    std::map<std::string, Versions> parts{};     // by the place in the story: "nodes/map/briefing/pages/0/text"
    std::map<std::string, Versions> left{};      // by its name: a text that no place shows
    std::map<std::string, Versions> texts{};     // all of them, by name
    std::map<std::string, std::string> names{};  // of the text of each place
    std::map<std::string, std::string> kinds{};  // of each station: "map", "ending"
    std::map<std::string, std::string> odd{};    // files of texts that are no list of them, as JSON
    std::string main{};                          // the first language
    bool script = false;                         // there is one, and it may show any text by its name
    std::string bytes{};  // the names and hashes of all files: a whole version, not its texts alone
    friend bool operator==(const Seen& a, const Seen& b) {
        return a.parts == b.parts && a.left == b.left && a.odd == b.odd;
    }
};

// The same files to the last byte; two versions can have the same texts and differ in a goal.
inline bool same_version(const Seen& a, const Seen& b) {
    return a.bytes == b.bytes;
}

// A value on one line. A long one is known by its beginning, its length and its hash: a campaign may have a million
// letters, and the walk remembers many states of it.
inline std::string json_of(const JsonValue& v) {
    std::string out = write_json(v);
    while (out.ends_with('\n')) {
        out.pop_back();
    }
    constexpr std::size_t kLong = 400, kShown = 24;
    return out.size() <= kLong
               ? out
               : std::format("{}...{}:{}\"", out.substr(0, kShown), out.size(), sha256_hex(out).substr(0, kShown));
}
inline std::string as_json(std::string_view words) {
    JsonValue v;
    v.type = JsonValue::Type::string;
    v.string = words;
    return json_of(v);
}
inline bool is_text(const std::string& json) {
    return json.starts_with('"');
}
// Without the blanks at its ends; they are no part of a star's name.
inline std::string bare(std::string_view words) {
    const std::size_t from = words.find_first_not_of(" \t\r\n");
    return from == std::string_view::npos
               ? std::string{}
               : std::string{words.substr(from, words.find_last_not_of(" \t\r\n") - from + 1)};
}
inline std::string without_blanks(const std::string& json) {
    const JsonParseResult read = parse_json(json);
    return read.value && read.value->is_string() ? as_json(bare(read.value->string)) : json;
}
inline bool is_blank(const std::string& json) {
    return is_text(json) && without_blanks(json) == "\"\"";
}

inline std::string word_of(const JsonValue& v, std::string_view member) {
    const JsonValue* word = v.is_object() ? v.find(member) : nullptr;
    return word != nullptr && word->is_string() ? word->string : std::string{};
}

inline void places_in(const JsonValue& v, const std::string& at, std::map<std::string, std::string>& out) {
    for (std::size_t i = 0; i < v.items.size(); ++i) {
        const std::string id = word_of(v.items[i], "id");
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
    std::vector<std::pair<std::string, std::string>> sorted = files.files;
    std::ranges::sort(sorted);
    for (const auto& [name, text] : sorted) {
        out.script = out.script || name == "script/main.lua";
        out.bytes += name + " " + sha256_hex(text) + "\n";
        const JsonParseResult read = name.ends_with(".json") ? parse_json(text) : JsonParseResult{};
        if (!read.value) {
            continue;
        }
        const JsonValue& file = *read.value;
        if (name == "campaign.json") {
            places_in(file, "", out.names);
            const JsonValue* package = file.find("package");
            out.main = package != nullptr ? word_of(*package, "default_language") : std::string{};
            if (const JsonValue* nodes = file.find("nodes")) {
                for (const JsonValue& node : nodes->items) {
                    out.kinds[word_of(node, "id")] = word_of(node, "kind");
                }
            }
        } else if (name.starts_with("text/") && !file.is_object()) {
            out.odd[name] = json_of(file);
        } else if (name.starts_with("text/")) {
            for (const JsonMember& m : file.members) {
                out.texts[m.key][name.substr(5, name.size() - 10)] = json_of(m.value);
            }
        }
    }
    // A page of a guide has a second text for a player who has the places marked with light.
    std::map<std::string, std::string> light;
    for (const auto& [place, name] : out.names) {
        if (place.find("/guide/") != std::string::npos && out.texts.contains(name + ".light")) {
            light[place + ".light"] = name + ".light";
        }
    }
    out.names.merge(light);
    std::set<std::string> shown;
    for (const auto& [place, name] : out.names) {
        out.parts[place] = out.texts.contains(name) ? out.texts[name] : Versions{};
        shown.insert(name);
    }
    for (const auto& [name, versions] : out.texts) {
        if (!shown.contains(name)) {
            out.left[name] = versions;
        }
    }
    return out;
}

// ---- what a step may do ---------------------------------------------------------------------------------------------

inline const std::string kNone{}, kWords{"*"}, kAnything{"?"};  // nothing stands there; some words; whatever

struct Allowed {
    std::map<std::pair<std::string, std::string>, std::string> becomes{};  // place and language: what stands there then
    std::function<bool(const std::string& place)> goes = [](const std::string&) { return false; };
    std::function<bool(const std::string& place)> loose = goes;  // its words in the first language are the program's
    std::function<std::string(const std::string& place)> moves = [](const std::string& p) { return p; };
    bool adds = false;
    // An id has got another name: what stands for it in the texts, and what has to stand there then. Every text that
    // has it follows, and nothing else in it, nor any other text.
    std::pair<std::string, std::string> renamed{};
};

// A text after such a renaming.
inline std::string after_renaming(std::string words, const std::pair<std::string, std::string>& renamed) {
    const auto& [from, to] = renamed;
    for (std::size_t at = from.empty() ? std::string::npos : words.find(from); at != std::string::npos;
         at = words.find(from, at + to.size())) {
        words.replace(at, from.size(), to);
    }
    return words;
}

inline bool fits(const std::string& wanted, const std::string& now) {
    return wanted == kAnything || (wanted == kWords ? is_text(now) && !is_blank(now) : wanted == now);
}

inline std::string version_in(const Versions& v, const std::string& language) {
    const auto found = v.find(language);
    return found != v.end() ? found->second : kNone;
}

// What no step may touch, whatever it is about: something else than a text, a list by a slip perhaps, and a file that
// is no list of texts. "" = it is all there.
inline std::string slip_taken(const Seen& before, const Seen& now) {
    for (const auto& [name, versions] : before.texts) {
        for (const auto& [language, json] : versions) {
            const auto found = now.texts.find(name);
            if (!is_text(json) && (found == now.texts.end() || version_in(found->second, language) != json)) {
                return std::format("the slip {} at {} in {} is gone", json, name, language);
            }
        }
    }
    for (const auto& [file, json] : before.odd) {
        if (const auto found = now.odd.find(file); found == now.odd.end() || found->second != json) {
            return std::format("the file {} was {} and is another", file, json);
        }
    }
    return {};
}

// Why the step from one state to the other has taken a text that nobody asked for; "" = it has not.
inline std::string taken(const Seen& before, const Seen& now, const Allowed& allowed) {
    if (std::string fault = slip_taken(before, now); !fault.empty()) {
        return fault;
    }
    // Something else than a text that another part still shows is not lost when this one gets words of its own.
    const auto still_shown = [&](const std::string& language, const std::string& words) {
        return std::ranges::any_of(now.parts,
                                   [&](const auto& part) { return version_in(part.second, language) == words; });
    };
    const auto same = [&](const std::string& was, const std::string& is) {
        return after_renaming(was, allowed.renamed) == is;
    };
    std::set<std::string> known;
    std::vector<const std::pair<const std::string, Versions>*> gone;
    for (const auto& part_before : before.parts) {
        const auto& [old, versions] = part_before;
        const std::string place = allowed.moves(old);
        const auto found = now.parts.find(place);
        if (found == now.parts.end()) {
            if (!allowed.goes(old)) {
                return std::format("{} is gone", old);
            }
            gone.push_back(&part_before);
            // Its text stays with every word of it when a script may show it.
            const auto text = now.texts.find(before.names.at(old));
            const auto all_there = [&](const auto& v) {
                return allowed.becomes.contains({old, v.first}) || same(v.second, version_in(text->second, v.first));
            };
            if (before.script && !versions.empty() &&
                (text == now.texts.end() || !std::ranges::all_of(versions, all_there))) {
                return std::format("{} is gone, and with it the text {} that the script may show", old,
                                   before.names.at(old));
            }
            continue;
        }
        known.insert(place);
        std::set<std::string> languages;
        for (const Versions* v : {&versions, &found->second}) {
            for (const auto& [language, words] : *v) {
                languages.insert(language);
            }
        }
        for (const auto& [at, words] : allowed.becomes) {  // also one that had none, and has none
            if (at.first == old) {
                languages.insert(at.second);
            }
        }
        for (const std::string& language : languages) {
            const std::string was = version_in(versions, language), is = version_in(found->second, language);
            const auto wanted = allowed.becomes.find({old, language});
            const bool right = wanted != allowed.becomes.end()
                                   ? fits(wanted->second, is)
                                   : same(was, is) || (language == now.main && allowed.loose(old) && is_text(is) &&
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
        // The field that was open there may have been filled in the same step.
        const auto moved = [&](const auto* part) {
            std::set<std::string> languages;
            for (const Versions* v : {&part->second, &versions}) {
                for (const auto& [language, words] : *v) {
                    languages.insert(language);
                }
            }
            return std::ranges::all_of(languages, [&](const std::string& language) {
                const auto wanted = allowed.becomes.find({part->first, language});
                const std::string is = version_in(versions, language);
                return wanted != allowed.becomes.end() ? fits(wanted->second, is)
                                                       : version_in(part->second, language) == is;
            });
        };
        if (std::ranges::any_of(gone, moved)) {
            continue;
        }
        for (const auto& [language, words] : versions) {
            if (language != now.main) {
                return std::format("the new {} speaks {}: {}", place, language, words);
            }
        }
    }
    for (const auto& [at, wanted] : allowed.becomes) {
        const auto part = now.parts.find(at.first);
        const std::string is = part != now.parts.end() ? version_in(part->second, at.second) : kNone;
        if (!before.parts.contains(at.first) && !fits(wanted, is)) {
            return std::format("the new {} in {} is {}, wanted {}", at.first, at.second, is, wanted);
        }
    }
    for (const auto& [name, versions] : before.left) {
        const auto found = now.left.find(name);
        const bool all = found != now.left.end() && std::ranges::all_of(versions, [&](const auto& v) {
                             return same(v.second, version_in(found->second, v.first));
                         });
        if (!all || found->second.size() != versions.size()) {
            return std::format("the text {} that no place shows was {}", name,
                               found == now.left.end() ? "taken" : "changed");
        }
    }
    return {};
}

}  // namespace openmoo2::test
