// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The reader of a mod (mod.hpp): mod.json, the words, the numbers of the rules, the names of things, with every check
// that needs no other mod.
#include "openmoo2/mods/mod.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <iterator>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

#include "openmoo2/core/battle_rule_defaults.hpp"
#include "openmoo2/core/font_letters.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/formats/own_name.hpp"
#include "openmoo2/formats/sound_decoder.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/package/fields.hpp"
#include "openmoo2/scripting/script_host.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/mod_switches.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::mods {

// The fonts of the game have other signs in these places: a tilde, the dot of a list, nothing (#2874).
constexpr std::string_view kDrawnAsOthers = "@^~";

using package::Fields;
using package::Place;
using package::Problem;

const package::Format& mod_format() noexcept {
    static constexpr std::array<Place, 18> kPlaces{{
        {.ending = ".json", .only = "mod"},
        {.ending = ".txt", .only = "readme"},
        {.ending = ".txt", .only = "licence"},
        {.ending = ".txt", .only = "license"},
        {.folder = "text/", .ending = ".json", .languages = true},
        {.folder = "rules/", .ending = ".json"},
        {.folder = "names/", .ending = ".json", .languages = true},
        {.folder = "sounds/", .ending = formats::kSoundEndings[0], .most = kMostSoundBytes},
        {.folder = "sounds/", .ending = formats::kSoundEndings[1], .most = kMostSoundBytes},
        {.folder = "sounds/", .ending = formats::kSoundEndings[2], .most = kMostSoundBytes},
        {.folder = "music/", .ending = formats::kSoundEndings[0], .most = package::kMostEntryBytes},
        {.folder = "music/", .ending = formats::kSoundEndings[1], .most = package::kMostEntryBytes},
        {.folder = "music/", .ending = formats::kSoundEndings[2], .most = package::kMostEntryBytes},
        {.folder = "pictures/", .ending = ".png", .most = kMostPictureBytes, .inside = true},
        {.folder = "script/", .ending = ".lua", .only = "main"},
        {.folder = "script/", .ending = ".lua", .only = "window"},
        {.folder = kLibFolder, .ending = ".lua"},
        // Known only so that a script in the wrong place gets a sentence of its own.
        {.folder = "scripts/", .ending = ".lua"},
    }};
    static const package::Format kFormat{.name = "openmoo2-mod",
                                         .major = 1,
                                         .minor = 0,
                                         .main_file = "mod.json",
                                         .ending = ".ommod",
                                         .the_package = {"the mod", "der Mod"},
                                         .places = kPlaces};
    return kFormat;
}

std::string place_name(std::string_view table, const sim::RuleLimit& shape, std::uint32_t row, std::uint32_t col) {
    return rule_place(table, shape.rows, shape.cols, row, col);
}

namespace {

constexpr std::size_t kMostHints = 50, kShown = 80;

// How the place of a number is written in a table of this shape, for a message: "economy.building_cost.0 to .48".
std::string places_of(std::string_view table, const sim::RuleLimit& shape, bool german) {
    if (shape.rows == 1 && shape.cols == 1) {
        return std::string{table};
    }
    const std::string_view to = german ? "bis" : "to";
    return std::format("{} {} {}", place_name(table, shape, 0, 0), to,
                       place_name(table, shape, shape.rows - 1, shape.cols - 1));
}

// A column of a table, or the one row of a table (col = -1).
struct Column {
    std::string_view table;
    int col = -1;
};
// Two columns with the same meaning; entry n of the first is entry n + step of the other.
struct Twins {
    Column one, other;
    int step = 0;
};
constexpr std::array kTwins{
    Twins{{"combat.weapons", 0}, {"design.weapon", 1}},
    Twins{{"combat.weapons", 4}, {"design.weapon", 5}},
    Twins{{"combat.shield_level"}, {"design.shield", 13}},
    Twins{{"combat.shield_tech"}, {"design.shield", 0}},
    Twins{{"combat.computer_attack"}, {"design.computer", 7}},
    Twins{{"combat.computer_tech"}, {"design.computer", 0}},
    Twins{{"combat.armour_bonus"}, {"design.armour", 1}},
    Twins{{"ground.armour", 0}, {"design.armour", 0}},
    Twins{{"combat.drive_tech"}, {"design.drive", 0}},
    Twins{{"movement.drive", 0}, {"design.drive", 0}, 1},
    Twins{{"movement.drive", 1}, {"design.drive", 25}, 1},
    Twins{{"combat.hull", 0}, {"design.hull", 4}},
    Twins{{"combat.hull", 1}, {"design.hull", 5}},
    Twins{{"combat.hull", 2}, {"design.hull", 6}},
    Twins{{"combat.hull", 3}, {"design.hull", 7}},
    Twins{{"combat.hull", 5}, {"design.hull", 8}},
    Twins{{"combat.hull_tactical", 0}, {"design.hull", 2}},
    Twins{{"combat.crew", 0}, {"turn.crew_level_start"}},
    Twins{{"combat.component", 0}, {"design.special", 19}},
    Twins{{"combat.component", 1}, {"design.special", 20}},
    Twins{{"movement.fuel_cell", 0}, {"design.fuel", 0}, 1},
    Twins{{"movement.fuel_cell", 1}, {"design.fuel", 1}, 1},
    Twins{{"economy.mineral_industry"}, {"galaxy.advanced_mine_yield"}},
    Twins{{"economy.climate_food"}, {"galaxy.food"}},
    Twins{{"economy.climate_food"}, {"events.planet_food"}},
    Twins{{"economy.size_farms"}, {"galaxy.farms"}},
    Twins{{"economy.size_pop_base"}, {"galaxy.advanced_size_room"}},
    Twins{{"economy.climate_pop_percent"}, {"galaxy.advanced_climate_percent"}},
    Twins{{"economy.maintenance_percent"}, {"galaxy.advanced_climate_upkeep"}},
    Twins{{"newgame.skill_kind"}, {"leaders.skill", 0}},
    Twins{{"newgame.skill_mask"}, {"leaders.skill", 1}},
};

class Reader {
public:
    Reader(const package::Archive& archive, const RuleFile& base, const sim::RuleLimits& limits, bool whole,
           const formats::FindPicture& pictures)
        : archive_(archive), base_(base), limits_(limits), whole_(whole), pictures_(pictures) {}

    ReadMod read() {
        const std::string main{mod_format().main_file};
        if (const auto json = file(main)) {
            Fields fields(main, out_.problems);
            const JsonParseResult parsed = parse_json(*json);
            const JsonValue* v = fields.object_of(parsed);
            // Of another format nothing else would make sense.
            if (v != nullptr && fields.format(*v, mod_format().name, mod_format().major, mod_format().minor)) {
                whole_file(*v, fields);
            }
        }
        if (!package::has_mistake(out_.problems)) {
            other_files();
        }
        out_.head = mod_->head;
        out_.title = mod_->words.has(mod_->head.title, mod_->head.default_language)
                         ? mod_->title(mod_->head.default_language)
                         : std::string{};
        if (!package::has_mistake(out_.problems)) {
            mod_->sha256 = archive_.sha256();
            mod_->content = to_hex(content_.finish());
            carry();
        }
        if (!package::has_mistake(out_.problems)) {
            out_.mod = mod_;
        }
        OPENMOO2_LOG_DEBUG("mods", "mod {} {}: {} numbers in {} tables, {} switches, {} problems, usable={}",
                           log::untrusted(mod_->head.id), mod_->head.version.text(), mod_->numbers.size(), mod_->tables,
                           mod_->switches.size(), out_.problems.size(), out_.mod != nullptr);
        return std::move(out_);
    }

private:
    void mistake(std::string file, std::uint32_t line, std::string en, std::string de) {
        package::tell(out_.problems, {.file = std::move(file), .line = line, .text = {std::move(en), std::move(de)}});
    }

    // A file of the package; it counts for the number of the content.
    std::optional<std::string> file(const std::string& name) {
        auto text = archive_.read(name);
        if (!text) {
            package::tell(out_.problems, text.error());
            return std::nullopt;
        }
        content_.update(std::format("{} {}\n", name, text->size()));
        content_.update(*text);
        if (archive_.has(kScriptFile) && !name.starts_with("rules/")) {
            carried_.emplace_back(name, *text);
        }
        return std::move(*text);
    }

    // The text of one file of the script; only its signs are looked at. Nothing of it runs before the player has said
    // yes.
    std::string script_text(std::string_view name) {
        auto text = file(std::string{name});
        if (!text) {
            return {};
        }
        if (text->empty()) {
            mistake(std::string{name}, 0, "the script is empty", "das Skript ist leer");
            return {};
        }
        if (const std::string why = scripting::check_script_text(*text); !why.empty()) {
            const scripting::ScriptPlace place = scripting::place_of(why);
            mistake(std::string{name}, place.line, std::string{place.words}, std::string{place.words});
            return {};
        }
        return std::move(*text);
    }
    // script/main.lua, and script/window.lua that fills the windows.
    void script_file() {
        const bool window = archive_.has(kWindowFile);
        if (!mod_->shown.empty() && !window) {
            mistake(std::string{mod_format().main_file}, 0,
                    std::format("\"shown\" is for the windows of a mod, and there is no {}", kWindowFile),
                    std::format("\"shown\" ist für die Fenster eines Mods, und es gibt keine Datei {}", kWindowFile));
        }
        if (std::ranges::find(mod_->panels, true) != mod_->panels.end() && !window) {
            mistake(std::string{mod_format().main_file}, 0,
                    std::format("\"panels\" are filled by {}, and there is none", kWindowFile),
                    std::format("\"panels\" werden von {} gefüllt, und es gibt diese Datei nicht", kWindowFile));
        }
        if (mod_->wants_orders() && !window) {
            mistake(std::string{mod_format().main_file}, 0,
                    std::format("\"orders\" are given by {}, and there is none", kWindowFile),
                    std::format("\"orders\" gibt {}, und es gibt diese Datei nicht", kWindowFile));
        }
        if (!archive_.has(kScriptFile)) {
            if (!mod_->variables.empty()) {
                mistake(std::string{mod_format().main_file}, 0,
                        std::format("\"variables\" are for a script, and there is no {}", kScriptFile),
                        std::format("\"variables\" sind für ein Skript, und es gibt keine Datei {}", kScriptFile));
            }
            const std::vector<std::string> lib = lib_names();
            if (window || !lib.empty()) {
                mistake(window ? std::string{kWindowFile} : lib.front(), 0,
                        std::format("a mod with this file needs {}, too", kScriptFile),
                        std::format("ein Mod mit dieser Datei braucht auch {}", kScriptFile));
            }
            return;
        }
        mod_->script = script_text(kScriptFile);
        if (window) {
            mod_->window = script_text(kWindowFile);
        }
        lib_files();
    }
    [[nodiscard]] std::vector<std::string> lib_names() const {
        std::vector<std::string> out;
        for (const package::PackedFile& f : archive_.files()) {
            if (f.name.starts_with(kLibFolder)) {
                out.push_back(f.name);
            }
        }
        return out;
    }
    // script/lib/NAME.lua: what both scripts may take with use() (#2953). Each of them is one script with all of these.
    void lib_files() {
        constexpr std::string_view kEnding = ".lua";
        const std::vector<std::string> names = lib_names();
        if (names.size() > scripting::kMostLibFiles) {
            mistake(std::string{kLibFolder}, 0,
                    std::format("{} files in it, at most {} are allowed", names.size(), scripting::kMostLibFiles),
                    std::format("{} Dateien darin, erlaubt sind höchstens {}", names.size(), scripting::kMostLibFiles));
            return;
        }
        for (const std::string& file_name : names) {
            const std::string name =
                file_name.substr(kLibFolder.size(), file_name.size() - kLibFolder.size() - kEnding.size());
            if (!scripting::is_id(name)) {
                mistake(file_name, 0,
                        std::format("the name of a file for use() must be small letters, digits and _, a letter first, "
                                    "at most {} characters",
                                    scripting::kMaxIdLength),
                        std::format("der Name einer Datei für use() darf nur Kleinbuchstaben, Ziffern und _ haben, "
                                    "zuerst einen Buchstaben, höchstens {} Zeichen",
                                    scripting::kMaxIdLength));
                continue;
            }
            if (std::string text = script_text(file_name); !text.empty()) {
                mod_->lib.push_back({.name = name, .text = std::move(text)});
            }
        }
        const auto too_long = [this](std::string_view name, const scripting::ScriptText& text) {
            if (!text.lib.empty() && text.bytes() > scripting::kMaxScriptBytes) {
                mistake(std::string{name}, 0,
                        std::format("it has {} bytes together with the files in {}, at most {} are allowed",
                                    text.bytes(), kLibFolder, scripting::kMaxScriptBytes),
                        std::format("sie hat zusammen mit den Dateien in {} {} Bytes, erlaubt sind höchstens {}",
                                    kLibFolder, text.bytes(), scripting::kMaxScriptBytes));
            }
        };
        too_long(kScriptFile, mod_->rule_script());
        if (!mod_->window.empty()) {
            too_long(kWindowFile, mod_->window_script());
        }
    }
    // What a save takes along of a mod with a script.
    void carry() {
        if (mod_->script.empty()) {
            return;
        }
        std::vector<formats::ZipFile> files;
        std::size_t bytes = 0;
        for (const auto& [name, text] : carried_) {
            files.push_back({.name = name, .bytes = {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}});
            bytes += text.size();
        }
        if (bytes > kMostCarried) {
            package::tell(out_.problems,
                          {.text = {std::format("mod.json, the texts and the script have {} bytes together; with a "
                                                "script at most {} are allowed, for every save holds them",
                                                bytes, kMostCarried),
                                    std::format("mod.json, die Texte und das Skript haben zusammen {} Bytes; mit einem "
                                                "Skript sind höchstens {} erlaubt, denn jeder Spielstand enthält sie",
                                                bytes, kMostCarried)}});
            return;
        }
        mod_->carried = formats::write_stored_zip(files);
        mod_->mark = sha256_hex(std::span<const std::uint8_t>{mod_->carried});
    }

    // A whole number of a variable, or `otherwise` when it is not there or wrong.
    static std::int64_t whole(const JsonValue& e, std::string_view name, std::int64_t least, std::int64_t most,
                              std::int64_t otherwise, const Fields& fields) {
        const JsonValue* m = e.find(name);
        if (m == nullptr) {
            return otherwise;
        }
        if (!m->is_integer() || m->integer < least || m->integer > most) {
            fields.mistake(
                m->line,
                std::format("\"{}\" must be a whole number from {} to {}, not {}", name, least, most, json_excerpt(*m)),
                std::format("\"{}\" muss eine ganze Zahl von {} bis {} sein, nicht {}", name, least, most,
                            json_excerpt(*m)));
            return otherwise;
        }
        return m->integer;
    }
    static bool truth(const JsonValue& e, std::string_view name, const Fields& fields) {
        const JsonValue* m = e.find(name);
        if (m != nullptr && !m->is_bool()) {
            fields.mistake(m->line, std::format("\"{}\" must be true or false, not {}", name, json_excerpt(*m)),
                           std::format("\"{}\" muss true oder false sein, nicht {}", name, json_excerpt(*m)));
            return false;
        }
        return m != nullptr && m->boolean;
    }

    // "variables": [{ "id": "debt", "type": "counter", "min": 0, "max": 1000, "each_empire": true }]
    void variables(const JsonValue& v, const Fields& fields) {
        for (const JsonValue& e : fields.list(v, "variables", 0, kMostVariables)) {
            if (fields.object(e, "variables")) {
                variable(e, fields);
            }
        }
    }
    // "shown": ["debt", "left"]: what act.show may note and window.lua may ask for.
    void shown(const JsonValue& v, const Fields& fields) {
        for (const JsonValue& e : fields.list(v, "shown", 0, kMostShown)) {
            if (!e.is_string() || !scripting::is_id(e.string)) {
                fields.mistake(
                    e.line,
                    std::format("a name in \"shown\" must be small letters, digits and _, a letter first, at "
                                "most {} characters, not {}",
                                scripting::kMaxIdLength, json_excerpt(e)),
                    std::format("ein Name in \"shown\" darf nur Kleinbuchstaben, Ziffern und _ haben, zuerst "
                                "einen Buchstaben, höchstens {} Zeichen, nicht {}",
                                scripting::kMaxIdLength, json_excerpt(e)));
            } else if (std::ranges::find(mod_->shown, e.string) != mod_->shown.end()) {
                fields.mistake(e.line, std::format("\"{}\" stands twice in \"shown\"", e.string),
                               std::format("\"{}\" steht zweimal in \"shown\"", e.string));
            } else {
                mod_->shown.push_back(e.string);
            }
        }
    }
    // "panels": ["map", "colony"]: the screens that window.lua fills a panel beside.
    void panels(const JsonValue& v, const Fields& fields) {
        for (const JsonValue& e : fields.list(v, "panels", 0, kPanelScreens.size())) {
            const auto at = e.is_string() ? std::ranges::find(kPanelScreens, e.string) : kPanelScreens.end();
            if (at == kPanelScreens.end()) {
                fields.mistake(e.line,
                               std::format("a screen in \"panels\" must be \"map\", \"colony\", \"colonies\" or "
                                           "\"fleets\", not {}",
                                           json_excerpt(e)),
                               std::format("ein Bildschirm in \"panels\" muss \"map\", \"colony\", \"colonies\" "
                                           "oder \"fleets\" sein, nicht {}",
                                           json_excerpt(e)));
            } else if (bool& has = mod_->panels.at(static_cast<std::size_t>(at - kPanelScreens.begin()));
                       std::exchange(has, true)) {
                fields.mistake(e.line, std::format("\"{}\" stands twice in \"panels\"", e.string),
                               std::format("\"{}\" steht zweimal in \"panels\"", e.string));
            }
        }
    }
    // "orders": ["press", "my_turn"]: when window.lua wants to order something for the player.
    void orders(const JsonValue& v, const Fields& fields) {
        for (const JsonValue& e : fields.list(v, "orders", 0, kOrderMoments.size())) {
            const auto at = e.is_string() ? std::ranges::find(kOrderMoments, e.string) : kOrderMoments.end();
            if (at == kOrderMoments.end()) {
                fields.mistake(
                    e.line,
                    std::format("a moment in \"orders\" must be \"press\" or \"my_turn\", not {}", json_excerpt(e)),
                    std::format("ein Moment in \"orders\" muss \"press\" oder \"my_turn\" sein, nicht {}",
                                json_excerpt(e)));
            } else if (bool& has = mod_->orders.at(static_cast<std::size_t>(at - kOrderMoments.begin()));
                       std::exchange(has, true)) {
                fields.mistake(e.line, std::format("\"{}\" stands twice in \"orders\"", e.string),
                               std::format("\"{}\" steht zweimal in \"orders\"", e.string));
            }
        }
    }
    void variable(const JsonValue& e, const Fields& fields) {
        constexpr std::array<std::string_view, 6> kParts{"id", "type", "min", "max", "start", "each_empire"};
        fields.only(e, "variables", kParts);
        const JsonValue* id = fields.need(e, "id");
        const JsonValue* type = fields.need(e, "type");
        if (id == nullptr || type == nullptr) {
            return;
        }
        const bool each = truth(e, "each_empire", fields);
        constexpr std::size_t kNumber = 3;  // "_13" behind the name of one for each empire
        const std::size_t longest = scripting::kMaxIdLength - (each ? kNumber : std::size_t{0});
        if (!id->is_string() || !scripting::is_id(id->string) || id->string.size() > longest) {
            fields.mistake(id->line,
                           std::format("\"id\" must be small letters, digits and _, a letter first, at most {} "
                                       "characters, not {}",
                                       longest, json_excerpt(*id)),
                           std::format("\"id\" darf nur Kleinbuchstaben, Ziffern und _ haben, zuerst einen Buchstaben, "
                                       "höchstens {} Zeichen, nicht {}",
                                       longest, json_excerpt(*id)));
            return;
        }
        if (!type->is_string() || (type->string != "flag" && type->string != "counter")) {
            fields.mistake(type->line,
                           std::format("\"type\" must be \"flag\" or \"counter\", not {}", json_excerpt(*type)),
                           std::format("\"type\" muss \"flag\" oder \"counter\" sein, nicht {}", json_excerpt(*type)));
            return;
        }
        ScriptVariable one{.id = id->string, .counter = type->string == "counter"};
        if (one.counter) {
            one.limits.min = whole(e, "min", -kMostCounter, kMostCounter, 0, fields);
            one.limits.max = whole(e, "max", -kMostCounter, kMostCounter, kMostCounter, fields);
            if (one.limits.min > one.limits.max) {
                fields.mistake(e.line,
                               std::format("the counter {} goes from {} to {}: \"min\" must be the smaller number",
                                           one.id, one.limits.min, one.limits.max),
                               std::format("der Zähler {} geht von {} bis {}: \"min\" muss die kleinere Zahl sein",
                                           one.id, one.limits.min, one.limits.max));
                return;
            }
            one.start = whole(e, "start", one.limits.min, one.limits.max,
                              std::clamp<std::int64_t>(0, one.limits.min, one.limits.max), fields);
        } else {
            for (const std::string_view of_counter : {"min", "max"}) {
                if (const JsonValue* m = e.find(of_counter)) {
                    fields.mistake(m->line, std::format("a flag has no \"{}\"", of_counter),
                                   std::format("ein Schalter (flag) hat kein \"{}\"", of_counter));
                }
            }
            one.start = truth(e, "start", fields) ? 1 : 0;
        }
        const std::string name = one.id;
        for (int n = 1; n <= (each ? sim::kMostEmpires : 1); ++n) {
            one.id = each ? std::format("{}_{}", name, n) : name;
            if (std::ranges::find(mod_->variables, one.id, &ScriptVariable::id) != mod_->variables.end()) {
                fields.mistake(e.line, std::format("\"{}\" stands twice in \"variables\"", one.id),
                               std::format("\"{}\" steht zweimal in \"variables\"", one.id));
                return;
            }
            mod_->variables.push_back(one);
        }
    }

    void whole_file(const JsonValue& v, const Fields& fields) {
        constexpr std::array<std::string_view, 10> kKnown{"$schema", "format",   "format_version", "package",
                                                          "after",   "not_with", "variables",      "shown",
                                                          "panels",  "orders"};
        fields.only(v, {}, kKnown);
        mod_->head = package::read_head(v, fields);
        const package::Head& head = mod_->head;
        const Version own = version();
        if (const package::PackageVersion here{{own.major, own.minor, own.patch}};
            head.needs_game && *head.needs_game > here) {
            fields.mistake(
                0, std::format("this mod needs OpenMOO2 {}, this is {}", head.needs_game->text(), here.text()),
                std::format("dieser Mod braucht OpenMOO2 {}, dies ist {}", head.needs_game->text(), here.text()));
        }
        for (const JsonValue& a : fields.list(v, "after", 0, kMostHints)) {
            if (const std::string id = other_mod(a, fields); !id.empty()) {
                mod_->after.push_back(id);
            }
        }
        for (const JsonValue& n : fields.list(v, "not_with", 0, kMostHints)) {
            if (!fields.object(n, "not_with")) {
                continue;
            }
            constexpr std::array<std::string_view, 2> kParts{"id", "why"};
            fields.only(n, "not_with", kParts);
            NotWith other;
            if (const JsonValue* m = fields.need(n, "id")) {
                other.id = other_mod(*m, fields);
            }
            if (const JsonValue* m = n.find("why")) {
                other.why = fields.text_name(*m, "why");
            }
            if (!other.id.empty()) {
                mod_->not_with.push_back(std::move(other));
            }
        }
        variables(v, fields);
        shown(v, fields);
        panels(v, fields);
        orders(v, fields);
    }
    // The id of another mod.
    std::string other_mod(const JsonValue& v, const Fields& fields) const {
        if (v.is_string() && package::is_package_id(v.string) && v.string != mod_->head.id) {
            return v.string;
        }
        fields.mistake(v.line, std::format("this must be the id of another mod, not {}", json_excerpt(v)),
                       std::format("hier muss die id eines anderen Mods stehen, nicht {}", json_excerpt(v)));
        return {};
    }

    void other_files() {
        bool scripts = false;
        for (const package::PackedFile& f : archive_.files()) {
            const std::string_view name = f.name;
            scripts = scripts || name.starts_with("scripts/");
        }
        if (scripts) {
            mistake(
                "scripts", 0,
                std::format("the scripts of a mod are {} and {}, and the files they use lie in {}", kScriptFile,
                            kWindowFile, kLibFolder),
                std::format("die Skripte eines Mods heißen {} und {}, und die Dateien, die sie benutzen, liegen in {}",
                            kScriptFile, kWindowFile, kLibFolder));
            return;
        }
        for (const package::PackedFile& f : archive_.files()) {
            if (f.name.starts_with("text/")) {
                words_file(f.name);
            } else if (f.name.starts_with("rules/")) {
                rules_file(f.name);
            } else if (f.name.starts_with("sounds/") || f.name.starts_with("music/")) {
                sound_file(f.name);
            } else if (f.name.starts_with("names/")) {
                names_file(f.name);
            } else if (f.name.starts_with("pictures/")) {
                picture_file(f.name);
            }
        }
        script_file();
        words_there();
        settle_names();
        settle_numbers();
        settle_switches();
    }

    // music/battle-1.wav, sounds/click.flac: its name must be one of ours, and the game must be able to play it.
    void sound_file(const std::string& name) {
        const bool music = name.starts_with("music/");
        const std::size_t begin = name.find('/') + 1;
        const std::string stem = name.substr(begin, name.rfind('.') - begin);
        const formats::SoundPlace* const place = formats::sound_place(music, stem);
        if (place == nullptr) {
            package::tell(out_.problems,
                          {.warning = true,
                           .file = name,
                           .text = {std::format("the game has no {} of this name (openmoo2-tool mod sounds lists them "
                                                "all): the file is left out",
                                                music ? "music" : "sound"),
                                    std::format("das Spiel hat {} mit diesem Namen (openmoo2-tool mod sounds zeigt "
                                                "alle): Die Datei bleibt weg",
                                                music ? "keine Musik" : "keinen Ton")}});
            return;
        }
        if (const auto other = std::ranges::find(mod_->sounds, place, &ModSound::place); other != mod_->sounds.end()) {
            package::tell(out_.problems, {.file = name,
                                          .text = {std::format("{} is for the same {}: keep one of them", other->file,
                                                               music ? "piece of music" : "sound"),
                                                   std::format("{} ist für {}: Behalte eine von beiden", other->file,
                                                               music ? "dasselbe Musikstück" : "denselben Ton")}});
            return;
        }
        if (whole_) {
            if (const auto all = archive_.read(name); !all) {
                package::tell(out_.problems, all.error());
                return;
            }
        }
        const auto bytes = archive_.look_into(name);
        if (!bytes) {
            Problem problem = bytes.error();
            problem.file = name;
            package::tell(out_.problems, std::move(problem));
            return;
        }
        auto shape = formats::read_sound_shape(**bytes, music);
        if (shape && whole_) {
            shape = formats::check_whole_sound(*bytes, *shape, music);
        }
        if (!shape) {
            package::tell(out_.problems, {.file = name,
                                          .text = {shape.error().en, shape.error().de},
                                          .held = shape.error().fault == formats::SoundFault::unreadable});
            return;
        }
        mod_->sounds.push_back({.place = place, .shape = *shape, .file = name, .where = archive_.place(name)});
    }

    // pictures/buffer0/161.png: the picture 161 of BUFFER0.LBX. Nothing is unpacked before its size is known to fit.
    void picture_file(const std::string& name) {
        const std::size_t begin = name.find('/') + 1, slash = name.find('/', begin);
        const std::string stem = name.substr(slash + 1, name.rfind('.') - slash - 1);
        const auto number = picture_number(name, stem);
        if (!number) {
            return;
        }
        ModPicture out{.archive = name.substr(begin, slash - begin) + ".LBX", .number = *number, .file = name};
        std::ranges::transform(out.archive, out.archive.begin(),
                               [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
        const auto size = picture_head(name);
        if (!size) {
            return;
        }
        out.size = *size;
        std::shared_ptr<const formats::PictureSlot> slot;
        if (pictures_) {
            auto found = pictures_(out.archive, out.number);
            if (!found) {
                picture_problem(name, found.error());
                return;
            }
            slot = std::move(*found);
            if (auto wrong = formats::size_problem(*slot, out.size)) {
                picture_problem(name, std::move(*wrong));
                return;
            }
        }
        const std::uint64_t dots = std::uint64_t{out.size.width} * out.size.height;
        if (dots > formats::kMaxPictureArea) {
            picture_problem(name, {.en = std::format("{} x {} dots are more than any picture of the game has",
                                                     out.size.width, out.size.height),
                                   .de = std::format("{} x {} Punkte sind mehr, als ein Bild des Spiels hat",
                                                     out.size.width, out.size.height)});
            return;
        }
        picture_dots_ += dots;
        if (picture_dots_ > kMostPictureDots) {
            if (picture_dots_ - dots <= kMostPictureDots) {  // said once
                picture_problem(name,
                                {.en = std::format("all pictures of a mod together may have {} million dots: make "
                                                   "two mods of it",
                                                   kMostPictureDots >> 20U),
                                 .de = std::format("alle Bilder eines Mods dürfen zusammen {} Millionen Punkte "
                                                   "haben: Mach zwei Mods daraus",
                                                   kMostPictureDots >> 20U)});
            }
            return;
        }
        if (slot || whole_) {
            const auto packed = archive_.read(name);
            if (!packed) {
                package::tell(out_.problems, packed.error());
                return;
            }
            const auto image =
                formats::decode_png_rgba({reinterpret_cast<const std::uint8_t*>(packed->data()), packed->size()});
            if (!image) {
                picture_problem(name, not_a_png(image.error()));
                return;
            }
            if (slot) {
                auto entry = formats::own_entry(*slot, *image);
                if (!entry) {
                    picture_problem(name, entry.error());
                    return;
                }
                out.entry = std::make_shared<const std::vector<std::uint8_t>>(std::move(*entry));
            }
        }
        mod_->pictures.push_back(std::move(out));
    }
    // "161"; nothing, with a word to the author, for a name this version has no use for.
    std::optional<std::size_t> picture_number(const std::string& name, std::string_view stem) {
        constexpr std::size_t kMost = 65535;  // entries of an archive
        std::size_t number = 0;
        const auto [end, fault] = std::from_chars(stem.data(), stem.data() + stem.size(), number);
        const bool whole = fault == std::errc{} && end == stem.data() + stem.size();
        if (whole && number <= kMost && std::to_string(number) == stem) {
            return number;
        }
        if (fault == std::errc{} && end != stem.data() + stem.size() && *end == '-') {
            picture_problem(name, {.en = "this version of OpenMOO2 cannot replace the pictures of animations yet",
                                   .de = "diese Version von OpenMOO2 kann Bilder von Animationen noch nicht ersetzen",
                                   .later = true});
            return std::nullopt;
        }
        picture_problem(name, {.en = "the name must be the number of a picture, such as 161.png",
                               .de = "der Name muss die Nummer eines Bildes sein, etwa 161.png",
                               .later = true});
        return std::nullopt;
    }
    std::optional<formats::PngSize> picture_head(const std::string& name) {
        const auto bytes = archive_.look_into(name);
        if (!bytes) {
            Problem problem = bytes.error();
            problem.file = name;
            package::tell(out_.problems, std::move(problem));
            return std::nullopt;
        }
        std::array<std::uint8_t, formats::kPngHeadBytes> head{};
        if ((*bytes)->size() < head.size()) {
            picture_problem(name, not_a_png(std::format("the file has {} bytes", (*bytes)->size())));
            return std::nullopt;
        }
        if (const auto fault = (*bytes)->read(0, head)) {
            picture_problem(name,
                            {.en = "it cannot be read now", .de = "es lässt sich gerade nicht lesen", .held = true});
            return std::nullopt;
        }
        const auto size = formats::png_size(head);
        if (!size) {
            picture_problem(name, not_a_png(size.error()));
            return std::nullopt;
        }
        return *size;
    }
    static formats::PictureProblem not_a_png(const std::string& why) {
        return {.en = std::format("it must be a PNG with 8 bits for each colour, not interlaced: {}", why),
                .de = std::format("es muss ein PNG mit 8 Bit je Farbe ohne Interlacing sein: {}", why)};
    }
    // One that a later version may use is left out, every other one is a mistake. For a player one that is for another
    // copy of the game is left out by itself, too: a picture changes no rule, and in a network game everybody has the
    // same mods whatever language the copies have (#3035). The author's tool refuses it.
    void picture_problem(const std::string& name, formats::PictureProblem why) {
        if (why.other_copy && !whole_) {
            why.later = true;
            mod_->pictures_elsewhere.push_back(name);
        }
        if (why.later) {
            why.en += ": the file is left out";
            why.de += ": Die Datei bleibt weg";
        }
        package::tell(
            out_.problems,
            {.warning = why.later, .file = name, .text = {std::move(why.en), std::move(why.de)}, .held = why.held});
    }

    // The language of text/en.json or names/en.json. One that mod.json does not name is told, and the file not used.
    std::optional<std::string> language_of(const std::string& name) {
        const std::size_t begin = name.find('/') + 1;
        std::string language = name.substr(begin, name.rfind('.') - begin);
        if (std::ranges::find(mod_->head.languages, language) == mod_->head.languages.end()) {
            package::tell(out_.problems,
                          {.warning = true,
                           .file = name,
                           .text = {"the language is not in \"languages\": the file is not used",
                                    "die Sprache steht nicht in \"languages\": Die Datei wird nicht verwendet"}});
            return std::nullopt;
        }
        return language;
    }

    void words_file(const std::string& name) {
        const auto language = language_of(name);
        if (!language) {
            return;
        }
        if (const auto json = file(name)) {
            mod_->words.read(*language, *json, name, out_.problems);
            mod_->words.each(*language, [&](const std::string& key, std::string& text) { as_drawn(key, text, name); });
        }
    }

    // A text as the game draws it (#3024): a sign that the letters of the game draw as another one is a stroke, as in a
    // name, and the author is told. What else the letters do not show as written, words_there() tells of the title, the
    // summary and the reasons; of the other texts it is told here, to the author only.
    void as_drawn(const std::string& key, std::string& text, const std::string& file) {
        std::string odd;
        for (char& c : text) {
            if (kDrawnAsOthers.find(c) != std::string_view::npos) {
                if (odd.find(c) == std::string::npos) {
                    odd += odd.empty() ? "" : " ";
                    odd += c;
                }
                c = '-';
            }
        }
        if (!odd.empty()) {
            package::tell(
                out_.problems,
                {.warning = true,
                 .file = file,
                 .text = {std::format("the text \"{}\" has signs that the game draws as other ones, a stroke stands in "
                                      "their place: {}",
                                      key, odd),
                          std::format("der Text \"{}\" hat Zeichen, für die das Spiel andere zeichnet; dort steht "
                                      "ein Strich: {}",
                                      key, odd)}});
        }
        const package::Head& head = mod_->head;
        const bool told_later = key == head.title || key == head.summary ||
                                std::ranges::find(mod_->not_with, key, &NotWith::why) != mod_->not_with.end();
        if (whole_ && !told_later) {
            signs_of(key, without_places(text), file);
        }
    }

    // The text without the places in braces that the game fills: {money}, {research} and {1} to {9}.
    static std::string without_places(const std::string& text) {
        std::string out = with_units(text, {.money = "", .research = ""});
        constexpr std::size_t kPlace = 3;  // "{1}"
        for (std::size_t at = out.find('{'); at != std::string::npos; at = out.find('{', at)) {
            if (at + kPlace <= out.size() && out[at + 1] >= '1' && out[at + 1] <= '9' && out[at + 2] == '}') {
                out.erase(at, kPlace);
            } else {
                ++at;
            }
        }
        return out;
    }

    // names/en.json: { "building:7": "Own Name" }. Not read with file(): what is only shown is no part of the content.
    void names_file(const std::string& name) {
        const auto language = language_of(name);
        if (!language) {
            return;
        }
        const auto json = archive_.read(name);
        if (!json) {
            package::tell(out_.problems, json.error());
            return;
        }
        const Fields fields(name, out_.problems);
        const JsonParseResult parsed = parse_json(*json);
        const JsonValue* all = fields.object_of(parsed);
        if (all == nullptr) {
            return;
        }
        NameList& list = mod_->names[*language];
        for (const auto& [key, value] : all->members) {
            const formats::ReadThing read = formats::read_named_thing(key);
            if (!read.inside) {
                no_such_thing(key, read.thing.kind, value.line, fields);
            } else if (name_fits(key, *read.thing.kind, value, fields)) {
                std::string shown = value.string;
                // An author is told (name_fits). Somebody who has the mod goes on with it, and reads a stroke there.
                std::ranges::replace_if(
                    shown, [](char c) { return kDrawnAsOthers.find(c) != std::string_view::npos; }, '-');
                list.emplace(key, std::move(shown));
            }
        }
    }

    // Once all languages are read: what one lacks comes from the default language.
    void settle_names() {
        const std::string& first = mod_->head.default_language;
        std::set<std::string> told;
        if (const auto list = mod_->names.find(first); list != mod_->names.end()) {
            belongs_together(first, list->second, told);
        }
        for (const auto& [language, own] : mod_->names) {
            if (language != first) {
                NameList list = own;
                if (const auto rest = mod_->names.find(first); rest != mod_->names.end()) {
                    list.insert(rest->second.begin(), rest->second.end());
                }
                belongs_together(language, list, told);
            }
        }
    }

    // `kind` null: not even that is right.
    static void no_such_thing(const std::string& key, const formats::NameKind* kind, std::uint32_t line,
                              const Fields& fields) {
        const std::string shown = log::untrusted(key, kShown);
        if (kind != nullptr) {
            const std::string first = formats::NamedThing{kind, kind->lowest}.written();
            const std::string last = formats::NamedThing{kind, kind->highest}.written();
            fields.mistake(line, std::format("there is no \"{}\", only {} to {}", shown, first, last),
                           std::format("\"{}\" gibt es nicht, nur {} bis {}", shown, first, last));
            return;
        }
        std::string kinds;
        for (const formats::NameKind& k : formats::name_kinds()) {
            kinds += (kinds.empty() ? "" : ", ") + std::string{k.name};
        }
        fields.mistake(
            line, std::format("\"{}\" must be a kind and a number like building:7; the kinds are {}", shown, kinds),
            std::format("\"{}\" muss eine Art und eine Zahl sein wie building:7; die Arten sind {}", shown, kinds));
    }

    // One line, no longer than the longest name of its kind, and only signs that the fonts of the game have, whatever
    // the language of the player's data is.
    [[nodiscard]] bool name_fits(const std::string& key, const formats::NameKind& kind, const JsonValue& value,
                                 const Fields& fields) const {
        const std::string text = fields.text(value, key, kind.longest);
        if (text.empty()) {
            return false;
        }
        std::string missing, turned;
        add_unshown_signs(text, missing, turned);
        const std::string signs = missing + (missing.empty() || turned.empty() ? "" : " ") + turned;
        if (!signs.empty()) {
            fields.mistake(
                value.line,
                std::format("\"{}\" has signs that the letters of the game do not have in every language: {}", key,
                            signs),
                std::format("\"{}\" enthält Zeichen, die es in der Schrift des Spiels nicht in jeder Sprache "
                            "gibt: {}",
                            key, signs));
            return false;
        }
        // Such a name also comes into texts of the game, where this sign means a place to be filled.
        if (text.find('%') != std::string::npos) {
            fields.mistake(value.line, std::format("\"{}\" must not have the sign %", key),
                           std::format("\"{}\" darf das Zeichen % nicht enthalten", key));
            return false;
        }
        if (const std::size_t at = text.find_first_of(kDrawnAsOthers); at != std::string::npos) {
            const std::string
                en =
                    std::format("\"{}\" must not have the sign {}, which the game draws as another one", key, text[at]),
                de =
                    std::format("\"{}\" darf das Zeichen {} nicht enthalten, weil das Spiel dafür ein anderes zeichnet",
                                key, text[at]);
            if (whole_) {
                fields.mistake(value.line, en, de);
                return false;
            }
            fields.warning(value.line, en, de);
        }
        // As it is drawn: a blank at which no line ends is a blank, an ellipsis is three signs.
        std::string shown;
        for (std::size_t at = 0; at < text.size(); at += utf8_sign(std::string_view{text}.substr(at))) {
            const std::string_view rest = std::string_view{text}.substr(at);
            shown += *font_sign(code_point(rest, utf8_sign(rest)));
        }
        if (shown.starts_with(' ') || shown.ends_with(' ')) {
            fields.mistake(value.line, std::format("\"{}\" must not begin or end with a blank", key),
                           std::format("\"{}\" darf nicht mit einem Leerzeichen beginnen oder enden", key));
            return false;
        }
        if (shown.size() > kind.longest) {
            fields.mistake(value.line,
                           std::format("\"{}\" has {} letters on the screen, at most {} are allowed", key, shown.size(),
                                       kind.longest),
                           std::format("\"{}\" hat auf dem Bildschirm {} Buchstaben, erlaubt sind höchstens {}", key,
                                       shown.size(), kind.longest));
            return false;
        }
        return true;
    }

    // What brings a building or a part of a ship is a technology with a name of its own, mostly the same one. Whoever
    // renames only one of the two gets both on the screen. The word for several weapons takes the own name of one.
    // `told`: what a list before this one has said.
    void belongs_together(const std::string& language, const NameList& list, std::set<std::string>& told) {
        constexpr std::size_t kNamed = 3;
        std::size_t count = 0;
        std::string some;
        const auto keeps = [&](const std::string& thing, const std::string& beside) {
            if (told.insert(std::format("{} {}", thing, beside)).second && ++count <= kNamed) {
                some += std::format("{}{} ({})", some.empty() ? "" : ", ", thing, beside);
            }
        };
        for (const formats::NameKind& kind : formats::name_kinds()) {
            for (int n = kind.lowest; n <= kind.highest; ++n) {
                const formats::NamedThing thing{&kind, n};
                const std::string key = thing.written();
                const std::string other = kind.one.empty() ? tech_of(thing) : std::format("{}:{}", kind.one, n);
                if (list.contains(key) && !other.empty() && !list.contains(other)) {
                    keeps(other, key);
                } else if (kind.one.empty() && !list.contains(key) && list.contains(other)) {
                    keeps(key, other);
                }
            }
        }
        if (count > 0) {
            const std::string more = count > kNamed ? std::format(" (+{})", count - kNamed) : std::string{};
            package::tell(
                out_.problems,
                {.warning = true,
                 .file = std::format("names/{}.json", language),
                 .text = {std::format("these keep the name of the game although the thing in brackets has an "
                                      "own one: {}{}",
                                      some, more),
                          std::format("diese behalten den Namen des Spiels, obwohl das Ding in Klammern einen "
                                      "eigenen hat: {}{}",
                                      some, more)}});
        }
    }
    // "technology:40" for "building:7"; empty = no technology brings it.
    [[nodiscard]] std::string tech_of(const formats::NamedThing& thing) const {
        const RuleTable* table = thing.kind->tech_table.empty() ? nullptr : base_.find(thing.kind->tech_table);
        if (table == nullptr) {
            return {};
        }
        const auto number = static_cast<std::uint32_t>(thing.number);
        const bool in_rows = table->rows > 1;  // the technology in the first column, else in the one row
        if (number >= (in_rows ? table->rows : table->cols)) {
            return {};
        }
        const std::int32_t tech = in_rows ? table->at(number, 0) : table->at(0, number);
        return tech > 0 ? std::format("technology:{}", tech) : std::string{};
    }

    // Warns of signs that the game's letters do not show as they are written (#2001).
    void signs_of(const std::string& name, const std::string& text, const std::string& file) {
        std::string missing, turned;
        add_unshown_signs(text, missing, turned);
        if (!missing.empty()) {
            package::tell(
                out_.problems,
                {.warning = true,
                 .file = file,
                 .text = {std::format("the text \"{}\" has signs that the letters of the game do not have: {}. "
                                      "The player sees a question mark, or a letter without its accent.",
                                      name, missing),
                          std::format("der Text \"{}\" enthält Zeichen, die es in der Schrift des Spiels nicht "
                                      "gibt: {}. Zu lesen ist dort ein Fragezeichen oder der Buchstabe ohne "
                                      "Akzent.",
                                      name, missing)}});
        }
        if (!turned.empty()) {
            package::tell(
                out_.problems,
                {.warning = true,
                 .file = file,
                 .text = {std::format("the text \"{}\" has signs that show as umlauts with German game data: {}", name,
                                      turned),
                          std::format("der Text \"{}\" hat Zeichen, die mit deutschen Spieldaten als Umlaute "
                                      "erscheinen: {}",
                                      name, turned)}});
        }
    }

    // The texts that mod.json names: the default language must have them; the title fits a line.
    void words_there() {
        constexpr std::size_t kLongestTitle = 60, kLongestReason = 200, kLongestSummary = 1000;
        const std::string& language = mod_->head.default_language;
        const std::string where = std::format("text/{}.json", language);
        const auto check = [&](const std::string& name, std::size_t longest) {
            if (name.empty()) {
                return;
            }
            if (!mod_->words.has(name, language)) {
                mistake(where, 0, std::format("the text \"{}\" is missing", name),
                        std::format("der Text \"{}\" fehlt", name));
                return;
            }
            for (const std::string& l : mod_->head.languages) {
                if (!mod_->words.has(name, l)) {
                    continue;  // told for the default language, whose text this one takes
                }
                const std::string text = mod_->words.find(name, l, language);
                const bool one_line = longest != kLongestSummary;
                if (longest == kLongestTitle && text.find_first_not_of(" \n") == std::string::npos) {
                    mistake(std::format("text/{}.json", l), 0, std::format("the text \"{}\" is empty", name),
                            std::format("der Text \"{}\" ist leer", name));
                    continue;
                }
                signs_of(name, text, std::format("text/{}.json", l));
                if (utf8_length(text) > longest || (one_line && text.find('\n') != std::string::npos)) {
                    mistake(std::format("text/{}.json", l), 0,
                            one_line ? std::format("the text \"{}\" must be one line of at most {} characters", name,
                                                   longest)
                                     : std::format("the text \"{}\" must have at most {} characters", name, longest),
                            one_line ? std::format("der Text \"{}\" muss eine Zeile mit höchstens {} Zeichen sein",
                                                   name, longest)
                                     : std::format("der Text \"{}\" darf höchstens {} Zeichen haben", name, longest));
                }
            }
        };
        check(mod_->head.title, kLongestTitle);
        check(mod_->head.summary, kLongestSummary);
        for (const NotWith& n : mod_->not_with) {
            check(n.why, kLongestReason);
        }
    }

    // rules/*.json: { "set": { "economy.building_cost.7": 45 }, "switches": { "opt.galaxy.no_wormholes": true } }; one
    // of the two may be missing.
    void rules_file(const std::string& name) {
        const auto json = file(name);
        if (!json) {
            return;
        }
        const Fields fields(name, out_.problems);
        const JsonParseResult parsed = parse_json(*json);
        const JsonValue* v = fields.object_of(parsed);
        if (v == nullptr) {
            return;
        }
        constexpr std::array<std::string_view, 3> kKnown{"$schema", "set", "switches"};
        fields.only(*v, {}, kKnown);
        const JsonValue* const switches = v->find("switches");
        if (switches != nullptr && fields.object(*switches, "switches")) {
            for (const auto& [id, value] : switches->members) {
                one_switch(name, id, value, fields);
            }
        }
        if (switches != nullptr && v->find("set") == nullptr) {
            return;
        }
        const JsonValue* list = fields.need(*v, "set");
        if (list == nullptr || !fields.object(*list, "set")) {
            return;
        }
        for (const auto& [place, value] : list->members) {
            if (mod_->numbers.size() == kMostNumbers) {
                fields.mistake(value.line, std::format("more than {} numbers", kMostNumbers),
                               std::format("mehr als {} Zahlen", kMostNumbers));
                return;
            }
            number(name, place, value, fields);
        }
    }

    // One switch of the Rules window: the Remake must offer it for a new game, and it is on or off.
    void one_switch(const std::string& name, const std::string& id, const JsonValue& value, const Fields& fields) {
        const std::string shown = log::untrusted(id, kShown);
        const sim::RuleOptionDef* const def = sim::find_rule_option(sim::rule_option_registry(), id);
        if (def == nullptr) {
            fields.mistake(
                value.line, std::format("there is no switch \"{}\" (openmoo2-tool mod switches lists them all)", shown),
                std::format("einen Schalter \"{}\" gibt es nicht (openmoo2-tool mod switches zeigt alle)", shown));
            return;
        }
        if (!sim::mod_may_set(*def)) {
            fields.mistake(value.line, std::format("the switch \"{}\" is not offered for a new game", shown),
                           std::format("der Schalter \"{}\" steht für ein neues Spiel nicht zur Wahl", shown));
            return;
        }
        if (!value.is_bool()) {
            fields.mistake(value.line, std::format("\"{}\" must be true or false, not {}", shown, json_excerpt(value)),
                           std::format("\"{}\" muss true oder false sein, nicht {}", shown, json_excerpt(value)));
            return;
        }
        mod_->switches.push_back({.id = id, .on = value.boolean, .file = name, .line = value.line});
    }

    // In a fixed order; one that is written twice, and two that exclude each other, are mistakes. There are no more of
    // them than switches, for each name stands once in a file.
    void settle_switches() {
        std::vector<Switch>& all = mod_->switches;
        std::ranges::stable_sort(all, {}, &Switch::id);
        for (std::size_t i = 0; i < all.size(); ++i) {
            const Switch& s = all[i];
            if (i > 0 && s.id == all[i - 1].id) {
                const Switch& first = all[i - 1];
                mistake(s.file, s.line,
                        std::format("\"{}\" stands in {} too, in line {}", s.id, first.file, first.line),
                        std::format("\"{}\" steht auch in {}, Zeile {}", s.id, first.file, first.line));
                continue;
            }
            const auto other =
                std::find_if(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(i),
                             [&s](const Switch& o) { return o.on && s.on && sim::exclude_each_other(o.id, s.id); });
            if (other != all.begin() + static_cast<std::ptrdiff_t>(i)) {
                mistake(s.file, s.line,
                        std::format("\"{}\" and \"{}\" ({}, line {}) exclude each other: only one of them can be true",
                                    s.id, other->id, other->file, other->line),
                        std::format("\"{}\" und \"{}\" ({}, Zeile {}) schließen einander aus: Nur einer davon kann "
                                    "true sein",
                                    s.id, other->id, other->file, other->line));
            }
        }
    }

    // One number: the table must be there, the place in it, and the value inside what the program allows.
    void number(const std::string& name, const std::string& place, const JsonValue& value, const Fields& fields) {
        const std::string shown = log::untrusted(place, kShown);
        const auto found = place_in(place);
        if (!found.known) {
            fields.mistake(value.line,
                           std::format("there is no rule \"{}\" (openmoo2-tool mod rules lists them all)", shown),
                           std::format("eine Regel \"{}\" gibt es nicht (openmoo2-tool mod rules zeigt alle)", shown));
            return;
        }
        const sim::RuleLimit& limit = found.known->second;
        if (!found.inside) {
            fields.mistake(value.line,
                           std::format("\"{}\" is no place of this table, whose numbers are {}", shown,
                                       places_of(found.known->first, limit, false)),
                           std::format("\"{}\" ist kein Platz dieser Tabelle, ihre Zahlen heißen {}", shown,
                                       places_of(found.known->first, limit, true)));
            return;
        }
        if (const auto only = only_value(found.known->first, found.col);
            only && (!value.is_integer() || value.integer != *only)) {
            fields.mistake(value.line, std::format("\"{}\" must be {}, not {}", shown, *only, json_excerpt(value)),
                           std::format("\"{}\" muss {} sein, nicht {}", shown, *only, json_excerpt(value)));
            return;
        }
        if (!value.is_integer() || value.integer < limit.lowest || value.integer > limit.highest) {
            fields.mistake(value.line,
                           std::format("\"{}\" must be a whole number from {} to {}, not {}", shown, limit.lowest,
                                       limit.highest, json_excerpt(value)),
                           std::format("\"{}\" muss eine ganze Zahl von {} bis {} sein, nicht {}", shown, limit.lowest,
                                       limit.highest, json_excerpt(value)));
            return;
        }
        mod_->numbers.push_back({.table = found.known->first,
                                 .row = found.row,
                                 .col = found.col,
                                 .value = static_cast<std::int32_t>(value.integer),
                                 .file = name,
                                 .line = value.line});
    }

    // "design.hull.2.0" as table, row and column. `known` = the table; `inside` = the place is one of it.
    struct Found {
        const sim::RuleLimits::value_type* known = nullptr;
        bool inside = false;
        std::uint32_t row = 0, col = 0;
    };
    [[nodiscard]] Found place_in(std::string_view place) const {
        Found out;
        std::array<std::uint32_t, 2> numbers{};
        std::size_t count = 0;
        std::string_view name = place;
        // The numbers at the end; a table whose own name ends with one is found first.
        while (true) {
            const auto table = limits_.find(name);
            if (table != limits_.end()) {
                const sim::RuleLimit& shape = table->second;
                out.known = &*table;
                const std::size_t wanted = shape.rows > 1 ? 2 : shape.cols > 1 ? 1 : 0;
                out.row = wanted == 2 ? numbers[0] : 0;
                out.col = wanted == 0 ? 0 : numbers[wanted - 1];
                out.inside = count == wanted && out.row < shape.rows && out.col < shape.cols;
                return out;
            }
            const std::size_t dot = name.rfind('.');
            if (dot == std::string_view::npos || count == numbers.size()) {
                return out;
            }
            const std::string_view word = name.substr(dot + 1);
            std::uint32_t n = 0;
            const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), n);
            if (error != std::errc{} || end != word.data() + word.size() || std::to_string(n) != word) {
                return out;
            }
            numbers = {n, numbers[0]};
            ++count;
            name = name.substr(0, dot);
        }
    }

    // In a fixed order; a place that is written twice, in two files, is a mistake.
    void settle_numbers() {
        std::vector<Number>& all = mod_->numbers;
        const auto where = [](const Number& n) { return std::tie(n.table, n.row, n.col); };
        std::ranges::stable_sort(all, [&](const Number& a, const Number& b) { return where(a) < where(b); });
        for (std::size_t i = 0; i < all.size(); ++i) {
            mod_->tables += i == 0 || all[i].table != all[i - 1].table ? std::size_t{1} : std::size_t{0};
            if (i > 0 && where(all[i]) == where(all[i - 1])) {
                const std::string place =
                    place_name(all[i].table, limits_.find(all[i].table)->second, all[i].row, all[i].col);
                mistake(all[i].file, all[i].line,
                        std::format("\"{}\" stands in {} too, in line {}", place, all[i - 1].file, all[i - 1].line),
                        std::format("\"{}\" steht auch in {}, Zeile {}", place, all[i - 1].file, all[i - 1].line));
            }
        }
        pairs();
    }

    // The number the mod has for a place, or null; only behind the sorting of settle_numbers(), which makes it quick.
    [[nodiscard]] const Number* changed_at(std::string_view table, std::uint32_t row, std::uint32_t col) const {
        const auto where = [](const Number& n) { return std::tuple{std::string_view{n.table}, n.row, n.col}; };
        const std::tuple wanted{table, row, col};
        const auto at = std::ranges::lower_bound(mod_->numbers, wanted, {}, where);
        return at != mod_->numbers.end() && where(*at) == wanted ? &*at : nullptr;
    }

    // Numbers that say the same thing in two tables (kTwins): whoever changes one of them alone makes a screen say
    // something else than the game does.
    void pairs() {
        for (const Number& n : mod_->numbers) {
            only_shown(n);
            without_effect(n);
            stat_pick(n);
            for (const Twins& t : kTwins) {
                for (const auto& [here, there, step] :
                     {std::tuple{t.one, t.other, t.step}, std::tuple{t.other, t.one, -t.step}}) {
                    if (n.table == here.table && (here.col < 0 || here.col == static_cast<int>(n.col))) {
                        twin_of(n, there, static_cast<int>(here.col < 0 ? n.col : n.row) + step);
                    }
                }
            }
        }
    }
    // The value and the divisor of a leader's skill: what it does is part of the program, but for the two that train
    // the crews (turn.crew_training_skills), so the table changes no more than the words of a window.
    void only_shown(const Number& n) {
        constexpr std::uint32_t kValue = 2, kDivisor = 3;
        const RuleTable* trains = base_.find("turn.crew_training_skills");
        if (n.table != "leaders.skill" || (n.col != kValue && n.col != kDivisor) || trains == nullptr ||
            std::ranges::find(trains->values, static_cast<std::int32_t>(n.row)) != trains->values.end()) {
            return;
        }
        const std::string mine = place_name(n.table, limits_.find(n.table)->second, n.row, n.col);
        package::tell(out_.problems,
                      {.warning = true,
                       .file = n.file,
                       .line = n.line,
                       .text = {std::format("\"{}\" changes only what the window of the leaders shows, not what the "
                                            "skill does",
                                            mine),
                                std::format("\"{}\" ändert nur, was das Fenster der Anführer zeigt, nicht, was die "
                                            "Fähigkeit bewirkt",
                                            mine)}});
    }
    // A number that says what one building gives its colony (#2943), not what it costs.
    [[nodiscard]] bool gives_by_building(const Number& n) const {
        return n.table.starts_with("economy.building_") && n.table != "economy.building_cost" &&
               n.table != "economy.building_upkeep" && limits_.find(n.table)->second.cols == sim::kBuildingFlagCount;
    }
    // Tables whose numbers do less than their place in the rule files suggests (#1987).
    void without_effect(const Number& n) {
        std::string en, de;
        if (n.table == "endgame.pick_codes") {
            en = "changes nothing: the score takes these amounts from \"newgame.pick_remap\"";
            de = "ändert nichts: Die Wertung nimmt diese Werte aus \"newgame.pick_remap\"";
        } else if (n.table == "endgame.pick_budget") {
            en = "changes only the score, not the picks the screen of an own race gives";
            de = "ändert nur die Wertung, nicht die Picks, die der Bildschirm für das eigene Volk gibt";
        } else if (gives_by_building(n) && !sim::stays_in_colony(static_cast<int>(n.col))) {
            en = std::format("has no use: a colony never keeps the building {}", n.col);
            de = std::format("nützt nichts: Keine Kolonie behält das Gebäude {}", n.col);
        } else {
            return;
        }
        const std::string mine = place_name(n.table, limits_.find(n.table)->second, n.row, n.col);
        package::tell(out_.problems,
                      {.warning = true,
                       .file = n.file,
                       .line = n.line,
                       .text = {std::format("\"{}\" {}", mine, en), std::format("\"{}\" {}", mine, de)}});
    }

    // What a pick of a group gives stands in newgame.pick_remap (play) and in race.stat_amount (the description of
    // the race), food, industry, science and tax in other units there (#1987). `n` is one of the two.
    void stat_pick(const Number& n) {
        constexpr std::array<std::int32_t, 9> kScale{1, 5, 10, 10, 5, 1, 1, 1, 1};
        std::size_t group = 0, option = 0;
        if (n.table == "newgame.pick_remap" && n.col >= 4) {
            group = (n.col - 1) / 3 - 1;
            option = (n.col - 1) % 3 + 1;
        } else if (n.table == "race.stat_amount" && n.col >= 1) {
            group = n.row;
            option = n.col;
        } else {
            return;
        }
        const RuleTable* play = base_.find("newgame.pick_remap");
        const RuleTable* shown = base_.find("race.stat_amount");
        const std::size_t at = 3 * (group + 1) + option;
        if (play == nullptr || shown == nullptr || group >= kScale.size() || at >= play->values.size()) {
            return;
        }
        const auto value = [&](std::string_view table, std::size_t row, std::size_t col, std::int32_t own) {
            const Number* const changed =
                changed_at(table, static_cast<std::uint32_t>(row), static_cast<std::uint32_t>(col));
            return changed == nullptr ? own : changed->value;
        };
        const std::int32_t given = value("newgame.pick_remap", 0, at, play->values[at]);
        const std::int32_t told =
            value("race.stat_amount", group, option,
                  shown->at(static_cast<std::uint32_t>(group), static_cast<std::uint32_t>(option)));
        if (given * kScale[group] == told) {
            return;
        }
        const std::string one = std::format("newgame.pick_remap.{}", at);
        const std::string other = std::format("race.stat_amount.{}.{}", group, option);
        const std::string mine = n.table == "race.stat_amount" ? other : one;
        const std::string its = n.table == "race.stat_amount" ? one : other;
        const std::string factor = kScale[group] == 1
                                       ? std::string{"the same number"}
                                       : std::format("race.stat_amount = {} x newgame.pick_remap", kScale[group]);
        const std::string faktor = kScale[group] == 1
                                       ? std::string{"dieselbe Zahl"}
                                       : std::format("race.stat_amount = {} x newgame.pick_remap", kScale[group]);
        package::tell(out_.problems,
                      {.warning = true,
                       .file = n.file,
                       .line = n.line,
                       .text = {std::format("\"{}\" and \"{}\" mean the same amount ({}): change both, or the race "
                                            "description says something else than the game does",
                                            mine, its, factor),
                                std::format("\"{}\" und \"{}\" meinen denselben Wert ({}): Ändere beide, sonst sagt "
                                            "die Beschreibung des Volks etwas anderes, als im Spiel gilt",
                                            mine, its, faktor)}});
    }

    // Warns when the mod leaves entry `at` of the other column as it is, or gives it another value.
    void twin_of(const Number& n, const Column& there, int at) {
        const auto table = base_.tables.find(there.table);
        const auto limit = limits_.find(there.table);
        const auto row = static_cast<std::uint32_t>(there.col < 0 ? 0 : at);
        const auto col = static_cast<std::uint32_t>(there.col < 0 ? at : there.col);
        if (at < 0 || table == base_.tables.end() || limit == limits_.end() || row >= table->second.rows ||
            col >= table->second.cols) {
            return;
        }
        const Number* const changed = changed_at(there.table, row, col);
        if ((changed == nullptr ? table->second.at(row, col) : changed->value) == n.value) {
            return;
        }
        const std::string mine = place_name(n.table, limits_.find(n.table)->second, n.row, n.col);
        const std::string its = place_name(there.table, limit->second, row, col);
        package::tell(out_.problems,
                      {.warning = true,
                       .file = n.file,
                       .line = n.line,
                       .text = {std::format("\"{}\" and \"{}\" mean the same number: change both, or a screen says "
                                            "something else than the game does",
                                            mine, its),
                                std::format("\"{}\" und \"{}\" meinen dieselbe Zahl: Ändere beide, sonst zeigt ein "
                                            "Bildschirm etwas anderes, als im Spiel gilt",
                                            mine, its)}});
    }

    const package::Archive& archive_;
    const RuleFile& base_;
    const sim::RuleLimits& limits_;
    bool whole_;
    const formats::FindPicture& pictures_;
    std::uint64_t picture_dots_ = 0;
    std::shared_ptr<Mod> mod_ = std::make_shared<Mod>();
    ReadMod out_{};
    Sha256 content_{};
    std::vector<std::pair<std::string, std::string>> carried_{};  // name and content, with a script only
};

}  // namespace

namespace {

// The things in the lists of the languages for which `counts` says yes.
template <class Counts>
std::vector<std::string> things_of(const Mod& mod, Counts counts) {
    std::set<std::string> all;
    for (const auto& [language, list] : mod.names) {
        for (const auto& [thing, name] : list) {
            if (counts(language)) {
                all.insert(thing);
            }
        }
    }
    return {all.begin(), all.end()};
}

}  // namespace

std::vector<std::string> Mod::named_things(std::string_view language) const {
    return things_of(*this, [&](std::string_view l) { return l == language || l == head.default_language; });
}

std::vector<std::string> Mod::named_things() const {
    return things_of(*this, [](std::string_view) { return true; });
}

std::optional<std::int32_t> only_value(std::string_view table, std::uint32_t col) noexcept {
    const auto& shots = battle_rule_defaults::fighter_shots;
    return table == shots.name && col == 0 ? std::optional{shots.values[0]} : std::nullopt;
}

ReadMod read_mod(const package::Archive& archive, const RuleFile& base, const sim::RuleLimits& limits, bool whole,
                 const formats::FindPicture& pictures) {
    return Reader{archive, base, limits, whole, pictures}.read();
}

}  // namespace openmoo2::mods
