// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The head of a package (head.hpp) and the reading of its fields (fields.hpp).
#include "openmoo2/package/head.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::package {
namespace {

constexpr std::size_t kLongestName = 80, kLongestSource = 200;
constexpr std::size_t kMostAuthors = 50, kMostLanguages = 30, kMostSources = 20, kMostNeeds = 50;

}  // namespace

// ---- fields ---------------------------------------------------------------------------------------------------------

void Fields::mistake(std::uint32_t line, std::string en, std::string de) const {
    tell(problems_, {.file = file_, .line = line, .text = {std::move(en), std::move(de)}});
}

void Fields::warning(std::uint32_t line, std::string en, std::string de) const {
    tell(problems_, {.warning = true, .file = file_, .line = line, .text = {std::move(en), std::move(de)}});
}

const JsonValue* Fields::object_of(const JsonParseResult& parsed) const {
    if (!parsed.value) {
        // The reader's words are English; they name line and column.
        mistake(parsed.error_line, std::format("this is not valid JSON ({})", parsed.error),
                std::format("das ist kein gültiges JSON ({})", parsed.error));
        return nullptr;
    }
    if (!parsed.value->is_object()) {
        mistake(parsed.value->line, "the file must be one object { }", "die Datei muss ein Objekt { } sein");
        return nullptr;
    }
    return &*parsed.value;
}

bool Fields::object(const JsonValue& v, std::string_view name) const {
    if (!v.is_object()) {
        mistake(v.line, std::format("\"{}\" must be an object {{ }}, not {}", name, json_excerpt(v)),
                std::format("\"{}\" muss ein Objekt {{ }} sein, nicht {}", name, json_excerpt(v)));
    }
    return v.is_object();
}

void Fields::only(const JsonValue& v, std::string_view name, std::span<const std::string_view> known) const {
    for (const auto& [word, value] : v.members) {
        if (std::ranges::find(known, std::string_view{word}) != known.end()) {
            continue;
        }
        constexpr std::size_t kShown = 60;
        const std::string shown = log::untrusted(word, kShown);
        const std::string where = name.empty() ? "" : std::format(" in \"{}\"", name);
        std::string en = std::format("there is no \"{}\"{}", shown, where);
        std::string de = std::format("\"{}\" gibt es{} nicht", shown, where);
        if (newer_) {
            warning(value.line, std::move(en), std::move(de));
        } else {
            mistake(value.line, std::move(en), std::move(de));
        }
    }
}

const JsonValue* Fields::need(const JsonValue& v, std::string_view name) const {
    const JsonValue* m = v.find(name);
    if (m == nullptr) {
        mistake(v.line, std::format("\"{}\" is missing", name), std::format("\"{}\" fehlt", name));
    }
    return m;
}

std::string Fields::text(const JsonValue& v, std::string_view name, std::size_t longest) const {
    if (!v.is_string() || v.string.empty() || utf8_length(v.string) > longest) {
        mistake(
            v.line, std::format("\"{}\" must be a text of 1 to {} characters, not {}", name, longest, json_excerpt(v)),
            std::format("\"{}\" muss ein Text mit 1 bis {} Zeichen sein, nicht {}", name, longest, json_excerpt(v)));
        return {};
    }
    if (const auto sign = hidden_sign(v.string)) {
        mistake(v.line, std::format("\"{}\" has a sign that cannot be seen ({})", name, *sign),
                std::format("\"{}\" enthält ein unsichtbares Zeichen ({})", name, *sign));
        return {};
    }
    return v.string;
}

std::string Fields::text_name(const JsonValue& v, std::string_view name) const {
    if (!v.is_string() || !is_text_key(v.string)) {
        mistake(v.line,
                std::format("\"{}\" must be the name of a text in the folder text (small letters, digits, _ and "
                            "dots), not {}",
                            name, json_excerpt(v)),
                std::format("\"{}\" muss der Name eines Textes im Ordner text sein (Kleinbuchstaben, Ziffern, _ und "
                            "Punkte), nicht {}",
                            name, json_excerpt(v)));
        return {};
    }
    return v.string;
}

std::span<const JsonValue> Fields::list(const JsonValue& v, std::string_view name, std::size_t least,
                                        std::size_t most) const {
    const JsonValue* m = least > 0 ? need(v, name) : v.find(name);
    if (m == nullptr) {
        return {};
    }
    if (!m->is_array() || m->items.size() < least || m->items.size() > most) {
        const std::string found = m->is_array() ? std::to_string(m->items.size()) : json_excerpt(*m);
        mistake(
            m->line, std::format("\"{}\" must be a list [ ] with {} to {} entries, not {}", name, least, most, found),
            std::format("\"{}\" muss eine Liste [ ] mit {} bis {} Einträgen sein, nicht {}", name, least, most, found));
        return {};
    }
    return m->items;
}

bool Fields::format(const JsonValue& v, std::string_view wanted, int major, int minor) {
    const JsonValue* word = need(v, "format");
    if (word != nullptr && word->string != wanted) {
        mistake(word->line, std::format("\"format\" must be \"{}\", not {}", wanted, json_excerpt(*word)),
                std::format("\"format\" muss \"{}\" sein, nicht {}", wanted, json_excerpt(*word)));
        return false;
    }
    const JsonValue* version = need(v, "format_version");
    if (word == nullptr || version == nullptr) {
        return false;
    }
    // "1.0" is read as "1.0.0".
    const auto numbers = version->is_string() ? PackageVersion::read(version->string + ".0") : std::nullopt;
    if (!numbers) {
        mistake(version->line,
                std::format("\"format_version\" must be like \"{}.{}\", not {}", major, minor, json_excerpt(*version)),
                std::format("\"format_version\" muss wie \"{}.{}\" aussehen, nicht {}", major, minor,
                            json_excerpt(*version)));
        return false;
    }
    if (numbers->numbers[0] != major) {
        const bool newer = numbers->numbers[0] > major;
        mistake(version->line,
                std::format("the format {} needs {} version of OpenMOO2, this one reads {}.x", version->string,
                            newer ? "a newer" : "an older", major),
                std::format("das Format {} braucht eine {} Version von OpenMOO2, diese liest {}.x", version->string,
                            newer ? "neuere" : "ältere", major));
        return false;
    }
    if (numbers->numbers[1] > minor) {
        newer_ = true;
        warning(version->line,
                std::format("the format {} is newer; what this version of OpenMOO2 does not know is left out",
                            version->string),
                std::format("das Format {} ist neuer; was diese Version von OpenMOO2 nicht kennt, bleibt weg",
                            version->string));
    }
    return true;
}

// ---- the head -------------------------------------------------------------------------------------------------------

namespace {

std::string id_of(const JsonValue& v, const Fields& f) {
    if (v.is_string() && is_package_id(v.string)) {
        return v.string;
    }
    f.mistake(v.line,
              std::format("\"id\" must be like \"your-name.your-title\" (small letters, digits, - and at least one "
                          "dot, at most {} characters), not {}",
                          kLongestId, json_excerpt(v)),
              std::format("\"id\" muss wie \"dein-name.dein-titel\" aussehen (Kleinbuchstaben, Ziffern, - und "
                          "mindestens ein Punkt, höchstens {} Zeichen), nicht {}",
                          kLongestId, json_excerpt(v)));
    return {};
}

std::optional<PackageVersion> version_of(const JsonValue& v, std::string_view name, const Fields& f) {
    const auto read = v.is_string() ? PackageVersion::read(v.string) : std::nullopt;
    if (!read) {
        f.mistake(v.line, std::format("\"{}\" must be like \"1.0.0\", not {}", name, json_excerpt(v)),
                  std::format("\"{}\" muss wie \"1.0.0\" aussehen, nicht {}", name, json_excerpt(v)));
    }
    return read;
}

std::string language_of(const JsonValue& v, std::string_view name, const Fields& f) {
    if (v.is_string() && is_language(v.string)) {
        return v.string;
    }
    f.mistake(v.line, std::format("\"{}\" must be like \"en\" or \"pt-BR\", not {}", name, json_excerpt(v)),
              std::format("\"{}\" muss wie \"en\" oder \"pt-BR\" aussehen, nicht {}", name, json_excerpt(v)));
    return {};
}

// One package that is needed.
Need read_need(const JsonValue& v, const Fields& f) {
    Need out;
    out.line = v.line;
    if (!f.object(v, "needs_mods")) {
        return out;
    }
    constexpr std::array<std::string_view, 3> kKnown{"id", "version", "sha256"};
    f.only(v, "needs_mods", kKnown);
    if (const JsonValue* m = f.need(v, "id")) {
        out.id = id_of(*m, f);
    }
    if (const JsonValue* m = f.need(v, "version")) {
        out.version = version_of(*m, "version", f).value_or(PackageVersion{});
    }
    if (const JsonValue* m = v.find("sha256")) {
        if (m->is_string() && is_sha256(m->string)) {
            out.sha256 = m->string;
        } else {
            f.mistake(m->line, "\"sha256\" must have 64 small hexadecimal digits",
                      "\"sha256\" muss 64 kleine hexadezimale Ziffern haben");
        }
    }
    return out;
}

Author read_author(const JsonValue& v, const Fields& f) {
    Author out;
    if (!f.object(v, "authors")) {
        return out;
    }
    constexpr std::array<std::string_view, 2> kKnown{"name", "role"};
    f.only(v, "authors", kKnown);
    if (const JsonValue* m = f.need(v, "name")) {
        out.name = f.text(*m, "name", kLongestName);
    }
    if (const JsonValue* m = v.find("role")) {
        out.role = f.text(*m, "role", kLongestName);
    }
    return out;
}

}  // namespace

Head read_head(const JsonValue& file, const Fields& f) {
    Head out;
    const JsonValue* p = f.need(file, "package");
    if (p == nullptr || !f.object(*p, "package")) {
        return out;
    }
    constexpr std::array<std::string_view, 12> kKnown{
        "id",        "version",          "title",      "summary",    "authors", "based_on", "licence",
        "languages", "default_language", "needs_game", "needs_mods", "series"};
    f.only(*p, "package", kKnown);
    if (const JsonValue* m = f.need(*p, "id")) {
        out.id = id_of(*m, f);
    }
    if (const JsonValue* m = f.need(*p, "version")) {
        out.version = version_of(*m, "version", f).value_or(PackageVersion{});
    }
    if (const JsonValue* m = f.need(*p, "title")) {
        out.title = f.text_name(*m, "title");
    }
    if (const JsonValue* m = p->find("summary")) {
        out.summary = f.text_name(*m, "summary");
    }
    if (const JsonValue* m = f.need(*p, "licence")) {
        out.licence = f.text(*m, "licence", kLongestName);
    }
    for (const JsonValue& a : f.list(*p, "authors", 1, kMostAuthors)) {
        out.authors.push_back(read_author(a, f));
    }
    for (const JsonValue& b : f.list(*p, "based_on", 0, kMostSources)) {
        out.based_on.push_back(f.text(b, "based_on", kLongestSource));
    }
    for (const JsonValue& l : f.list(*p, "languages", 1, kMostLanguages)) {
        out.languages.push_back(language_of(l, "languages", f));
    }
    if (const JsonValue* m = f.need(*p, "default_language")) {
        out.default_language = language_of(*m, "default_language", f);
        if (!out.default_language.empty() &&
            std::ranges::find(out.languages, out.default_language) == out.languages.end()) {
            f.mistake(m->line, std::format("the default language {} is not in \"languages\"", out.default_language),
                      std::format("die Sprache {} steht nicht in \"languages\"", out.default_language));
        }
    }
    if (const JsonValue* m = p->find("needs_game")) {
        out.needs_game = version_of(*m, "needs_game", f);
    }
    for (const JsonValue& n : f.list(*p, "needs_mods", 0, kMostNeeds)) {
        if (Need need = read_need(n, f); !need.id.empty()) {
            out.needs_mods.push_back(std::move(need));
        }
    }
    return out;
}

}  // namespace openmoo2::package
