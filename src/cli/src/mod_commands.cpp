// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tool for the authors of mods: the same reader and the same limits as the game (openmoo2::mods).
#include "openmoo2/cli/mod_commands.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "cli_common.hpp"
#include "openmoo2/cli/png.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/picture_book.hpp"
#include "openmoo2/content/rule_set.hpp"  // raw rules: the tool lists the tables themselves
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/formats/own_picture.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/mods/mod.hpp"
#include "openmoo2/mods/order.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/package/archive.hpp"
#include "openmoo2/scripting/page.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/mod_switches.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::cli {
namespace {

using namespace common;

constexpr OptionSpec kRulesOption{"--rules", true};
constexpr OptionSpec kDataOption{"--data-dir", true};

char lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}
char upper(char c) noexcept {
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

// The author's own copy of the game: the folder of --data-dir, else the one that the game uses.
fs::path data_folder(const Args& args) {
    return args.has("--data-dir") ? content::from_utf8(args.value("--data-dir")) : content::default_data_dir();
}

using Tables = content::GameRules;  // raw rules: a mod changes the tables themselves, no game is played here

// The program's own rule tables, or those of --rules. `limited`: gets the numbers of the player's own tables that are
// beyond a limit narrowed since; the game goes on with them limited, so the tool does, too (#2157).
Expected<Tables, CommandResult> tables(const Args& args, std::vector<sim::KeptNumber>* limited = nullptr) {
    const auto root = content::find_rule_root(content::executable_dir(), content::from_utf8(args.value("--rules")));
    if (!root) {
        return Unexpected{
            CommandResult{.code = ExitCode::unavailable, .error_code = "rules-not-found", .message = root.error()}};
    }
    const sim::KeptNumbers running(limited);
    auto rules = content::load_game_rules(*root);  // raw rules: see Tables
    if (!rules) {
        return Unexpected{failure("bad-rules", rules.error())};
    }
    return std::move(*rules);
}

std::string problems_json(const std::vector<package::Problem>& problems) {
    std::string out;
    for (const package::Problem& p : problems) {
        out += std::format("{}{{\"warning\": {}, \"file\": {}, \"line\": {}, \"text\": {}}}", out.empty() ? "" : ", ",
                           p.warning ? "true" : "false", json_quote(p.file), p.line, json_quote(p.text.en));
    }
    return "[" + out + "]";
}

// Whether the mod gives the whole setting the option is a step of back to the original: it names steps, none is on.
bool original_setting(const mods::Mod& mod, const mods::Switch& s) {
    const std::vector<std::string_view> line = sim::ids_of_line(s.id);
    return line.size() > 1 && std::ranges::none_of(mod.switches, [&line](const mods::Switch& other) {
               return other.on && std::ranges::find(line, other.id) != line.end();
           });
}

// Switches that do as they say and still surprise an author.
void note_switches(const mods::Mod& mod, std::vector<package::Problem>& problems) {
    std::vector<std::string> on;
    for (const mods::Switch& s : mod.switches) {
        if (s.on) {
            on.push_back(s.id);
        }
    }
    for (const mods::Switch& s : mod.switches) {
        if (!s.on && std::ranges::find(sim::network_needs(), s.id) != sim::network_needs().end()) {
            package::tell(
                problems,
                {.warning = true,
                 .file = s.file,
                 .line = s.line,
                 .text = {std::format("every network game needs \"{}\": with this mod nobody can join one", s.id),
                          std::format("jedes Netzwerkspiel braucht \"{}\": Mit diesem Mod kann niemand einem "
                                      "beitreten",
                                      s.id)}});
        }
        if (const sim::GalaxySetting* const setting = sim::galaxy_setting_of(s.id);
            s.on && setting != nullptr && sim::galaxy_setting_idle(*setting, on)) {
            package::tell(problems,
                          {.warning = true,
                           .file = s.file,
                           .line = s.line,
                           .text = {std::format("\"{}\" does nothing beside \"opt.galaxy.no_space_monsters\", "
                                                "which this mod switches on, too",
                                                s.id),
                                    std::format("\"{}\" bewirkt nichts neben \"opt.galaxy.no_space_monsters\", "
                                                "das dieser Mod auch einschaltet",
                                                s.id)}});
        }
    }
}

// A mod that was read, with the tables it was read against.
struct Checked {
    Tables rules{};
    std::shared_ptr<const package::Archive> archive{};
    mods::ReadMod read{};
    mods::ScriptReport script{};  // tried without a game; its problems stand in `read`, too
};
Expected<Checked, CommandResult> check(const Args& args) {
    std::vector<sim::KeptNumber> limited;
    auto rules = tables(args, &limited);
    if (!rules) {
        return Unexpected{rules.error()};
    }
    Checked out{.rules = std::move(*rules)};
    const fs::path path = content::from_utf8(args.positional[0]);
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        return Unexpected{failure("file-not-found", std::format("{}: no such file or folder", args.positional[0]))};
    }
    const sim::RuleLimits limits = content::rule_limits(*out.rules.numbers);
    auto archive = package::Archive::open(mods::mod_format(), path);
    if (!archive) {
        out.read.problems.push_back(archive.error());
        return out;
    }
    out.archive = std::move(*archive);
    // Pictures must fit those of the author's own copy; without one only their files are looked at.
    std::unique_ptr<content::DataFiles> files;
    std::unique_ptr<content::PictureBook> book;
    formats::FindPicture find;
    if (std::ranges::any_of(out.archive->files(),
                            [](const package::PackedFile& f) { return f.name.starts_with("pictures/"); })) {
        files = std::make_unique<content::DataFiles>(data_folder(args));
        if (files->error().empty()) {
            book = std::make_unique<content::PictureBook>(*files);
            find = [&book](std::string_view archive_name, std::size_t entry) {
                return book->find(archive_name, entry);
            };
        } else if (args.has("--data-dir")) {
            return Unexpected{failure("file-not-found", files->error())};
        }
    }
    out.read = mods::read_mod(*out.archive, *out.rules.numbers, limits, true, find);
    if (!find && out.read.mod && !out.read.mod->pictures.empty()) {
        package::tell(out.read.problems,
                      {.warning = true,
                       .text = {"size and colours of the pictures were not checked: that needs your copy of the game "
                                "(--data-dir FOLDER)",
                                "Größe und Farben der Bilder wurden nicht geprüft: Dazu braucht es deine Kopie des "
                                "Spiels (--data-dir ORDNER)"}});
    }
    std::string name = content::to_utf8(path.filename());
    std::ranges::transform(name, name.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    if (!fs::is_directory(path, ec) && !name.ends_with(mods::mod_format().ending)) {
        package::tell(out.read.problems,
                      {.warning = true,
                       .text = {"in its folder mods the game takes only files whose name ends in .ommod",
                                "in seinem Ordner mods nimmt das Spiel nur Dateien, deren Name auf .ommod endet"}});
    }
    if (out.read.mod) {
        note_switches(*out.read.mod, out.read.problems);
        out.script = mods::try_script(*out.read.mod);
        for (const package::Problem& p : out.script.problems) {
            package::tell(out.read.problems, p);
        }
        // Each number is allowed; whether all of them together are, the readers of the tables say.
        const auto changed = mods::apply_mods(*out.rules.numbers, {out.read.mod}, {0}, limits);
        if (const std::string fault = content::new_numbers_fault(*out.rules.numbers, changed.numbers); !fault.empty()) {
            package::Problem clash = mods::clash_of(fault, {out.read.mod}, {0}, limits).problem;
            // With the numbers of the mods it needs it may be all right: the game looks at them together.
            if (!out.read.mod->head.needs_mods.empty()) {
                clash.warning = true;
                clash.text.en += " (without the mods it needs)";
                clash.text.de += " (ohne die Mods, die er braucht)";
            }
            out.read.problems.push_back(std::move(clash));
        }
    }
    for (const sim::KeptNumber& n : limited) {
        package::Said text{std::format("your rule tables: {}: {} is outside {}..{}, the game takes {}", n.where,
                                       n.value, n.lowest, n.highest, n.used),
                           std::format("deine Regeltabellen: {}: {} liegt außerhalb von {} bis {}, das Spiel nimmt {}",
                                       n.where, n.value, n.lowest, n.highest, n.used)};
        if (n.twice) {  // beyond no limit: a research branch that stands twice
            text = {std::format("your rule tables: {}: branch {} stands twice, the game shows branch {} there", n.where,
                                n.value, n.used),
                    std::format("deine Regeltabellen: {}: Zweig {} steht doppelt, das Spiel zeigt dort Zweig {}",
                                n.where, n.value, n.used)};
        }
        package::tell(out.read.problems, {.warning = true, .text = std::move(text)});
    }
    return out;
}

std::string_view on_off(bool on) {
    return on ? "on" : "off";
}

// The switches the Remake recommends: what a new game begins with until the player chooses.
std::vector<std::string> recommended_switches() {
    return sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
}

bool changes_nothing(const mods::Mod& mod) {
    return mod.numbers.empty() && mod.switches.empty() && mod.sounds.empty() && mod.pictures.empty() &&
           mod.named_things().empty() && mod.script.empty();
}

// The files of the folder that are none of the mod: a wrong ending or a capital letter is easily overlooked.
std::string left_out_text(const Checked& checked) {
    std::string out;
    if (checked.archive) {
        for (const std::string& name : checked.archive->passed_over()) {
            out += std::format(
                "note: {} is left out: it is no file of a mod (a link, or a wrong folder, ending or name; names have "
                "small letters, digits, _ and - only)\n",
                name);
        }
    }
    return out;
}

// The failure with every mistake and warning, one to a line.
CommandResult refused(const Checked& checked, std::string_view name) {
    std::string all;
    for (const package::Problem& p : checked.read.problems) {
        all += std::format("\n  {}{}", p.warning ? "note: " : "", p.sentence(Language::english));
    }
    if (const std::string others = left_out_text(checked); !others.empty()) {
        all += "\n" + others.substr(0, others.size() - 1);
    }
    return failure("bad-mod", std::format("{}: this mod cannot be used{}", name, all));
}

// The `mod check` command.
CommandResult run_check(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {kRulesOption, kDataOption};
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    if (args.positional.size() != 1) {
        return usage_error("expected one mod: mod check FILE.ommod or mod check FOLDER");
    }
    const auto checked = check(args);
    if (!checked) {
        return checked.error();
    }
    if (package::has_mistake(checked->read.problems)) {
        return refused(*checked, args.positional[0]);
    }
    const mods::Mod& mod = *checked->read.mod;
    const mods::ScriptReport& script = checked->script;
    const sim::RuleLimits limits = content::rule_limits(*checked->rules.numbers);
    CommandResult r;
    r.data = {{"id", mod.head.id},
              {"version", mod.head.version.text()},
              {"title", mod.title("en")},
              {"numbers", std::to_string(mod.numbers.size())},
              {"tables", std::to_string(mod.tables)},
              {"switches", std::to_string(mod.switches.size())},
              {"sounds", std::to_string(mod.sounds.size())},
              {"pictures", std::to_string(mod.pictures.size())},
              {"names", std::to_string(mod.named_things().size())},
              {"script", mod.script.empty() ? "none"
                         : mod.lib.empty()  ? std::format("{} bytes", mod.script.size())
                                            : std::format("{} bytes, and {} files in {}", mod.script.size(),
                                                          mod.lib.size(), mods::kLibFolder)},
              {"sha256", mod.sha256.empty() ? "- (a folder has none)" : mod.sha256},
              {"content_sha256", mod.content}};
    std::string numbers;
    for (const mods::Number& n : mod.numbers) {
        const std::string place = mods::place_name(n.table, limits.at(n.table), n.row, n.col);
        const std::int32_t before = checked->rules.numbers->find(n.table)->at(n.row, n.col);
        r.text += std::format("  {}: {} instead of {}\n", place, n.value, before);
        numbers += std::format("{}{{\"name\": {}, \"value\": {}, \"before\": {}}}", numbers.empty() ? "" : ", ",
                               json_quote(place), n.value, before);
    }
    std::string switches;
    const std::vector<std::string> recommended = recommended_switches();
    for (const mods::Switch& s : mod.switches) {
        const bool before = std::ranges::binary_search(recommended, s.id);
        r.text += std::format("  {}: {} instead of {} ({}){}\n", s.id, on_off(s.on), on_off(before),
                              sim::find_rule_option(sim::rule_option_registry(), s.id)->name_en,
                              original_setting(mod, s) ? ": the whole setting goes the original's way" : "");
        switches += std::format("{}{{\"name\": {}, \"value\": {}, \"before\": {}}}", switches.empty() ? "" : ", ",
                                json_quote(s.id), s.on, before);
    }
    std::string sounds;
    for (const mods::ModSound& s : mod.sounds) {
        const formats::SoundShape& w = s.shape;
        const std::string bits = w.kind == formats::SoundKind::ogg ? std::string{} : std::format(" {} bit,", w.bits);
        r.text += std::format("  {}: {} ({:.2f} s, {} Hz, {},{} {})\n", s.file, s.place->en, w.seconds(), w.rate,
                              w.channels == 1 ? "mono" : "stereo", bits, to_string(w.kind));
        sounds += std::format(
            "{}{{\"file\": {}, \"what\": {}, \"seconds\": {:.2f}, \"rate\": {}, \"channels\": {}, \"bits\": {}, "
            "\"kind\": {}}}",
            sounds.empty() ? "" : ", ", json_quote(s.file), json_quote(s.place->en), w.seconds(), w.rate, w.channels,
            w.bits, json_quote(to_string(w.kind)));
    }
    std::string pictures;
    for (const mods::ModPicture& p : mod.pictures) {
        r.text += std::format("  {}: {} x {}\n", p.file, p.size.width, p.size.height);
        pictures += std::format(
            "{}{{\"file\": {}, \"archive\": {}, \"number\": {}, \"width\": {}, \"height\": {}, \"fits\": {}}}",
            pictures.empty() ? "" : ", ", json_quote(p.file), json_quote(p.archive), p.number, p.size.width,
            p.size.height, p.entry ? "true" : "null");
    }
    std::string names;
    for (const auto& [language, list] : mod.names) {
        for (const auto& [thing, name] : list) {
            r.text += std::format("  {} ({}): {}\n", thing, language, name);
            names += std::format("{}{{\"thing\": {}, \"language\": {}, \"name\": {}}}", names.empty() ? "" : ", ",
                                 json_quote(thing), json_quote(language), json_quote(name));
        }
    }
    std::string moments;
    for (const std::string& event : script.events) {
        moments += (moments.empty() ? "" : ", ") + json_quote(event);
    }
    std::string lib;
    for (const scripting::LibFile& file : mod.lib) {
        const std::string name = std::format("{}{}.lua", mods::kLibFolder, file.name);
        r.text += std::format("  {}: {} bytes\n", name, file.text.size());
        lib += std::format("{}{{\"file\": {}, \"bytes\": {}}}", lib.empty() ? "" : ", ", json_quote(name),
                           file.text.size());
    }
    if (!mod.script.empty()) {
        r.text += std::format("  {}: {}; at most {} of {} instructions in an event of the trial\n", mods::kScriptFile,
                              moments.empty() ? "listens to nothing" : "listens to " + moments, script.instructions,
                              scripting::kModLimits.instructions);
        if (script.window_instructions > 0) {
            r.text += std::format("  {}: at most {} of {} instructions to fill its page\n", mods::kWindowFile,
                                  script.window_instructions, scripting::kWindowLimits.instructions);
        }
        if (script.panel_instructions > 0) {
            r.text += std::format("  {}: at most {} of {} instructions to fill a panel\n", mods::kWindowFile,
                                  script.panel_instructions, scripting::kPanelLimits.instructions);
        }
        if (script.cut_short) {
            r.text += "note: the script does so much work that not everything was tried\n";
        }
    }
    for (const package::Problem& p : checked->read.problems) {
        r.text += std::format("note: {}\n", p.sentence(Language::english));
    }
    r.text += left_out_text(*checked);
    if (changes_nothing(mod)) {
        r.text += "note: this mod changes nothing\n";
    }
    std::string others;
    for (const std::string& name : checked->archive->passed_over()) {
        others += (others.empty() ? "" : ", ") + json_quote(name);
    }
    r.json_data = std::format(
        "{{\"id\": {}, \"version\": {}, \"title\": {}, \"sha256\": {}, \"content_sha256\": {}, \"numbers\": [{}], "
        "\"switches\": [{}], \"sounds\": [{}], \"pictures\": [{}], \"names\": [{}], \"script\": {}, \"warnings\": {}, "
        "\"left_out\": [{}]}}",
        json_quote(mod.head.id), json_quote(mod.head.version.text()), json_quote(mod.title("en")),
        json_quote(mod.sha256), json_quote(mod.content), numbers, switches, sounds, pictures, names,
        mod.script.empty()
            ? std::string{"null"}
            : std::format("{{\"bytes\": {}, \"moments\": [{}], \"instructions\": {}, \"all_tried\": {}, "
                          "\"window\": {}, \"files\": [{}]}}",
                          mod.script.size(), moments, script.instructions, script.cut_short ? "false" : "true",
                          mod.window.empty()
                              ? std::string{"null"}
                              : std::format("{{\"bytes\": {}, \"instructions\": {}, \"panel_instructions\": {}}}",
                                            mod.window.size(), script.window_instructions, script.panel_instructions),
                          lib),
        problems_json(checked->read.problems), others);
    return r;
}

// The `mod pack` command: an author's folder as one file, once it is without a mistake.
CommandResult run_pack(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {kRulesOption, kDataOption, {"--force", false}};
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    const std::string_view ending = mods::mod_format().ending;
    if (args.positional.size() != 2 || !args.positional[1].ends_with(ending)) {
        return usage_error(std::format("expected a folder and a file: mod pack FOLDER NAME{}", ending));
    }
    const auto checked = check(args);
    if (!checked) {
        return checked.error();
    }
    if (package::has_mistake(checked->read.problems)) {
        return refused(*checked, args.positional[0]);
    }
    if (!checked->read.mod->sha256.empty()) {
        return usage_error("the first name must be the folder of a mod, not a file");
    }
    const fs::path out = content::from_utf8(args.positional[1]);
    std::error_code ec;
    if (fs::exists(out, ec) && !args.has("--force")) {
        return failure("output-exists", std::format("{} exists already (--force replaces it)", args.positional[1]));
    }
    std::vector<std::string> texts;
    std::vector<formats::ZipFile> files;
    texts.reserve(checked->archive->files().size());
    for (const package::PackedFile& f : checked->archive->files()) {
        auto text = checked->archive->read(f.name);
        if (!text) {
            return failure("bad-mod", text.error().sentence(Language::english));
        }
        texts.push_back(std::move(*text));
        files.push_back({.name = f.name, .bytes = bytes_of(texts.back())});
    }
    const std::vector<std::uint8_t> bytes = formats::write_stored_zip(files);
    // What was written is read like any stranger's file before it is called a mod.
    const auto again = package::Archive::read_bytes(mods::mod_format(), bytes, args.positional[1]);
    if (!again) {
        return failure("bad-mod", again.error().sentence(Language::english));
    }
    if (const auto problem = replace_file(out, bytes)) {
        return failure("io", std::format("{}: {}", args.positional[1], file_problem_text(*problem, bytes.size())));
    }
    CommandResult r;
    r.data = {{"file", content::to_utf8(out.filename())},
              {"files", std::to_string(files.size())},
              {"bytes", std::to_string(bytes.size())},
              {"sha256", (*again)->sha256()}};
    for (const package::Problem& p : checked->read.problems) {
        r.text += std::format("note: {}\n", p.sentence(Language::english));
    }
    r.text += left_out_text(*checked);
    if (changes_nothing(*checked->read.mod)) {
        r.text += "note: this mod changes nothing\n";
    }
    return r;
}

// The `mod rules` command: every number a mod can change.
CommandResult run_rules(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {kRulesOption};
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    if (args.positional.size() > 1) {
        return usage_error("expected at most one beginning of a name: mod rules [economy.]");
    }
    const auto rules = tables(args);
    if (!rules) {
        return rules.error();
    }
    const std::string_view begins = args.positional.empty() ? std::string_view{} : args.positional[0];
    CommandResult r;
    std::string json;
    std::size_t shown = 0;
    for (const auto& [name, limit] : content::rule_limits(*rules->numbers)) {
        if (!name.starts_with(begins)) {
            continue;
        }
        ++shown;
        const RuleTable& table = *rules->numbers->find(name);
        std::string values;
        std::string but;  // places that may have one value only
        for (std::uint32_t col = 0; col < limit.cols; ++col) {
            if (const auto only = mods::only_value(name, col)) {
                but += std::format("; {} must be {}", mods::place_name(name, limit, 0, col), *only);
            }
        }
        r.text += std::format("{} ({} to {}{})\n", name, limit.lowest, limit.highest, but);
        for (std::uint32_t row = 0; row < limit.rows; ++row) {
            r.text += std::format("  {}:", mods::place_name(name, limit, row, 0));
            for (std::uint32_t col = 0; col < limit.cols; ++col) {
                r.text += std::format(" {}", table.at(row, col));
                values += std::format("{}{}", values.empty() ? "" : ", ", table.at(row, col));
            }
            r.text += '\n';
        }
        json += std::format(
            "{}{{\"name\": {}, \"rows\": {}, \"columns\": {}, \"lowest\": {}, \"highest\": {}, \"values\": [{}]}}",
            json.empty() ? "" : ", ", json_quote(name), limit.rows, limit.cols, limit.lowest, limit.highest, values);
    }
    if (shown == 0) {
        return failure("no-such-rule", std::format("no rule begins with '{}'", begins));
    }
    r.data = {{"tables", std::to_string(shown)}};
    r.json_data = std::format("{{\"tables\": [{}]}}", json);
    return r;
}

// The `mod switches` command: every switch of the Rules window a mod can set.
CommandResult run_switches(const CommandContext& ctx) {
    Args args;
    if (std::string error = parse_args(ctx.args, {}, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    if (args.positional.size() > 1) {
        return usage_error("expected at most one beginning of a name: mod switches [opt.galaxy.]");
    }
    const std::string_view begins = args.positional.empty() ? std::string_view{} : args.positional[0];
    const std::vector<std::string> recommended = recommended_switches();
    CommandResult r;
    std::string json;
    std::size_t shown = 0;
    for (const sim::RuleOptionDef& def : sim::rule_option_registry()) {
        if (!sim::mod_may_set(def) || !def.id.starts_with(begins)) {
            continue;
        }
        ++shown;
        const bool on = std::ranges::binary_search(recommended, def.id);
        std::string others;
        for (const std::string_view other : sim::ids_of_line(def.id)) {
            if (other != def.id && sim::mod_may_set(*sim::find_rule_option(sim::rule_option_registry(), other))) {
                others += (others.empty() ? "" : ", ") + json_quote(other);
            }
        }
        r.text += std::format("{}: {} ({})\n", def.id, on_off(on), def.name_en);
        if (!others.empty()) {
            r.text += std::format("  not together with {}\n", others);
        }
        json += std::format("{}{{\"name\": {}, \"recommended\": {}, \"what\": {}, \"not_with\": [{}]}}",
                            json.empty() ? "" : ", ", json_quote(def.id), on, json_quote(def.name_en), others);
    }
    if (shown == 0) {
        return failure("no-such-switch", std::format("no switch begins with '{}'", begins));
    }
    r.data = {{"switches", std::to_string(shown)}};
    r.json_data = std::format("{{\"switches\": [{}]}}", json);
    return r;
}

// The `mod sounds` command: every piece of music and every sound a file can take the place of.
CommandResult run_sounds(const CommandContext& ctx) {
    Args args;
    if (std::string error = parse_args(ctx.args, {}, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    if (!args.positional.empty()) {
        return usage_error("mod sounds takes no names: it lists them all");
    }
    CommandResult r;
    std::string json;
    for (const formats::SoundPlace& p : formats::sound_places()) {
        const std::string file = formats::sound_file_name(p);
        r.text += std::format("{:<30} {}\n", file, p.en);
        json += std::format("{}{{\"file\": {}, \"music\": {}, \"what\": {}}}", json.empty() ? "" : ", ",
                            json_quote(file), p.music ? "true" : "false", json_quote(p.en));
    }
    r.data = {{"sounds", std::to_string(formats::sound_places().size())}};
    r.json_data = std::format("{{\"sounds\": [{}]}}", json);
    return r;
}

// The `mod picture` command: a still picture of the author's own copy as the file that takes its place, and its
// colours as a list for a painting program.
CommandResult run_picture(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {kDataOption, {"--out", true}, {"--colours", false}, {"--force", false}};
    constexpr std::uint64_t kMostNumber = 65535;
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    std::uint64_t number = 0;
    if (args.positional.size() != 2 || !parse_uint(args.positional[1], kMostNumber, number)) {
        return usage_error("expected an archive and a number: mod picture BUFFER0 0");
    }
    if (args.has("--colours") && !args.has("--out")) {
        return usage_error("--colours writes a file: --out DIR says where");
    }
    std::string archive{args.positional[0]};
    std::ranges::transform(archive, archive.begin(), upper);
    if (!archive.ends_with(".LBX")) {
        archive += ".LBX";
    }
    const fs::path data = data_folder(args);
    content::DataFiles files(data);
    if (!files.error().empty()) {
        return failure("file-not-found", files.error());
    }
    content::PictureBook book(files);
    const auto slot = book.find(archive, static_cast<std::size_t>(number));
    if (!slot) {
        return failure("no-such-picture", slot.error().en);
    }
    const auto image = formats::picture_for_author(**slot);
    if (!image) {
        return failure("no-such-picture", image.error());
    }
    const std::vector<std::uint8_t> numbers = formats::free_numbers(**slot);
    std::string folder = archive.substr(0, archive.size() - 4);
    std::ranges::transform(folder, folder.begin(), lower);
    const std::string name = std::format("{}/{}", folder, number);
    CommandResult r;
    r.data = {{"file", std::format("pictures/{}.png", name)},
              {"size", std::format("{} x {}", image->width, image->height)},
              {"colours", std::to_string(numbers.size())}};
    std::string written;
    if (args.has("--out")) {
        const fs::path out = content::from_utf8(args.value("--out"));
        std::error_code ec;
        if (fs::equivalent(out, data, ec)) {
            return failure("output-in-source-folder", "--out must not be the folder of the game's data");
        }
        std::vector<std::pair<fs::path, std::vector<std::uint8_t>>> all;
        all.emplace_back(out / content::from_utf8(name + ".png"),
                         encode_png_rgba(image->width, image->height, image->rgba));
        if (args.has("--colours")) {
            // The palette file of GIMP, which other painting programs read, too.
            std::string list = std::format("GIMP Palette\nName: {}\nColumns: 16\n#\n", name);
            for (const std::uint8_t n : numbers) {
                const formats::Vga6& c = (*slot)->ways.front().at(n);
                list += std::format("{:3} {:3} {:3}\t{}\n", formats::expand_6bit(c.r), formats::expand_6bit(c.g),
                                    formats::expand_6bit(c.b), n);
            }
            all.emplace_back(out / content::from_utf8(name + ".gpl"),
                             std::vector<std::uint8_t>(list.begin(), list.end()));
        }
        for (const auto& [path, bytes] : all) {
            if (fs::exists(path, ec) && !args.has("--force")) {
                return failure("output-exists",
                               std::format("{} exists already (--force replaces it)", path.generic_string()));
            }
        }
        for (const auto& [path, bytes] : all) {
            fs::create_directories(path.parent_path(), ec);
            if (const auto problem = replace_file(path, bytes)) {
                return failure("io",
                               std::format("{}: {}", path.generic_string(), file_problem_text(*problem, bytes.size())));
            }
            r.data.emplace_back("written", content::to_utf8(path));
            written += (written.empty() ? "" : ", ") + json_quote(content::to_utf8(path));
        }
        r.text = "These files are game data: never publish them as they are.\n";
    }
    r.json_data = std::format(
        "{{\"file\": {}, \"width\": {}, \"height\": {}, \"colours\": {}, \"written\": [{}], \"game_data\": true}}",
        json_quote(std::format("pictures/{}.png", name)), image->width, image->height, numbers.size(), written);
    return r;
}

}  // namespace

// Adds the commands for mods.
void register_mod_commands(Tool& tool) {
    tool.add({.area = "mod",
              .action = "check",
              .summary = "whether the game can use a mod, what it changes, and every mistake with file and line",
              .usage = "FILE|FOLDER [--rules DIR] [--data-dir DIR]",
              .examples = "  openmoo2-tool mod check busy-yards\n  openmoo2-tool --json mod check busy-yards.ommod\n"
                          "The same reader and limits as the game's. The mod is only read, never modified.\n",
              .run = run_check});
    tool.add({.area = "mod",
              .action = "pack",
              .summary = "the folder of a mod as one .ommod file, once it is without a mistake",
              .usage = "FOLDER FILE.ommod [--force] [--rules DIR] [--data-dir DIR]",
              .examples = "  openmoo2-tool mod pack busy-yards busy-yards.ommod\n"
                          "The same folder always gives the same file and the same check number.\n",
              .run = run_pack});
    tool.add({.area = "mod",
              .action = "rules",
              .summary = "every number of the rules a mod can change: name, lowest and highest value, value now",
              .usage = "[BEGINNING] [--rules DIR]",
              .examples = "  openmoo2-tool mod rules\n  openmoo2-tool mod rules economy.building\n"
                          "A line shows a row of the table, named by its first number; what rows and columns mean is\n"
                          "written above each table in data/rules/classic-1.31.\n",
              .run = run_rules});
    tool.add({.area = "mod",
              .action = "switches",
              .summary = "every switch of the rules a mod can set for a new game, and whether it is recommended",
              .usage = "[BEGINNING]",
              .examples = "  openmoo2-tool mod switches\n  openmoo2-tool mod switches opt.galaxy\n"
                          "on and off are what a new game begins with until the player chooses. Of switches that do\n"
                          "not go together one can be on; with all of them off the original's way counts.\n",
              .run = run_switches});
    tool.add({.area = "mod",
              .action = "sounds",
              .summary = "every piece of music and every sound a file of a mod or of the player can take the place of",
              .usage = "",
              .examples = "  openmoo2-tool mod sounds\n"
                          "The names are those of the files in a mod; each may end in .flac or .ogg instead of .wav.\n"
                          "What a file must be: https://github.com/kejoat/open-moo2/blob/main/docs/modding/sounds.md\n",
              .run = run_sounds});
    tool.add({.area = "mod",
              .action = "picture",
              .summary = "a still picture of your own copy as the file that takes its place: size, colours, PNG",
              .usage = "ARCHIVE NUMBER [--out DIR [--colours] [--force]] [--data-dir DIR]",
              .examples = "  openmoo2-tool mod picture buffer0 0\n"
                          "  openmoo2-tool mod picture buffer0 0 --out my-mod/pictures --colours\n"
                          "--out writes DIR/buffer0/0.png, --colours its palette beside it (.gpl, for painting\n"
                          "programs). openmoo2-viewer shows all pictures with their numbers.\n",
              .run = run_picture});
}

}  // namespace openmoo2::cli
