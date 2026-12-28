// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/campaign_commands.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "cli_common.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/storage.hpp"

namespace openmoo2::cli {
namespace {

using namespace common;

// A list of texts for --json.
std::string json_list(const std::vector<std::string>& texts) {
    std::string out = "[";
    for (const std::string& t : texts) {
        out += (out.size() == 1 ? "" : ", ") + json_quote(t);
    }
    return out + "]";
}

// The folder of the campaign that a command names, by itself or by its campaign.json.
Expected<fs::path, CommandResult> folder_of(const std::string& name, bool german = false) {
    fs::path folder = path_from_text(name);
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) {
        if (folder.filename() != "campaign.json") {
            return Unexpected{
                usage_error(std::format("{}: name the folder of the campaign or its campaign.json", name))};
        }
        folder = folder.has_parent_path() ? folder.parent_path() : fs::path{"."};
    }
    if (!fs::exists(folder / "campaign.json", ec)) {
        return Unexpected{failure(
            "file-not-found",
            std::format(
                "{}: {}", name,
                german ? "In diesem Ordner gibt es kein campaign.json. Liegt es einen Ordner tiefer, oder heißt es "
                         "campaign.json.txt?"
                       : "there is no campaign.json in this folder. Does it lie one folder deeper, or is it called "
                         "campaign.json.txt?"))};
    }
    return folder;
}

// One line of a list of mistakes.
std::string told(const campaign::Problem& p, bool german) {
    const std::string_view kind = p.warning ? (german ? "Hinweis" : "warning") : (german ? "Fehler" : "mistake");
    return std::format("{}: {}\n", kind, p.sentence(german));
}

// What keeps a campaign from being played, the mistakes first.
CommandResult not_playable(const std::string& name, std::vector<campaign::Problem> problems, bool german) {
    std::ranges::stable_partition(problems, [](const campaign::Problem& p) { return !p.warning; });
    std::string all = german ? "Diese Kampagne ist noch nicht spielbar:" : "this campaign cannot be played yet:";
    for (const campaign::Problem& p : problems) {
        all += "\n  " + told(p, german);
        all.pop_back();
    }
    return failure("bad-campaign", std::format("{}: {}", name, all));
}

// What a script is and hears, as one line (#159); empty without one.
std::string about_script(const campaign::Package& package, const campaign::ScriptReport& report, bool german) {
    const std::string* text = campaign::script_of(package);
    if (text == nullptr) {
        return {};
    }
    std::string events;
    for (const std::string& e : report.events) {
        events += (events.empty() ? "" : ", ") + e;
    }
    if (events.empty()) {
        return german ? "Das Skript hört auf keinen Zeitpunkt: Ohne on(...) tut es nichts.\n"
                      : "The script listens to no moment: without on(...) it does nothing.\n";
    }
    const std::uint64_t part = report.instructions * 100 / scripting::Limits{}.instructions;
    const std::string_view cut = !report.cut_short ? std::string_view{}
                                 : german          ? "Es rechnet viel, darum wurde nicht alles probiert.\n"
                                                   : "It calculates much, so not everything was tried.\n";
    const std::string_view turns = !report.turns_left_out ? std::string_view{}
                                   : german ? "Es nennt mehr Zahlen, als als Spielzug probiert werden: Spiel es auch.\n"
                                            : "It names more numbers than are tried as turns: play it, too.\n";
    return german ? std::format(
                        "Das Skript hat {} Bytes und hört auf {}. Ohne Spiel ausprobiert, {} Aufrufe mit erfundenen "
                        "Antworten; der längste\nbrauchte {} % dessen, was ein Aufruf rechnen darf.\n{}{}",
                        text->size(), events, report.trials, part, cut, turns)
                  : std::format(
                        "The script has {} bytes and listens to {}. Tried without a game, {} calls with made-up "
                        "answers; the longest\ntook {} % of the work one call may do.\n{}{}",
                        text->size(), events, report.trials, part, cut, turns);
}

// The `campaign check` command.
CommandResult run_campaign_check(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {{"--language", true}};
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    const std::string_view language = args.has("--language") ? args.value("--language") : "en";
    if (args.positional.size() != 1 || (language != "en" && language != "de")) {
        return usage_error("expected one campaign: campaign check FOLDER [--language en|de]");
    }
    const bool german = language == "de";
    const std::string name{args.positional[0]};
    const auto folder = folder_of(name, german);
    if (!folder) {
        return folder.error();
    }
    auto files = campaign::read_folder(*folder, german);
    if (!files) {
        return failure("bad-campaign", files.error());
    }
    const auto package = campaign::open_package(std::move(*files));
    if (!package) {
        return not_playable(name, package.error(), german);
    }
    // A script is tried here, for its author; the game runs nothing of it before the player has said yes (#159).
    const campaign::ScriptReport script = campaign::try_script(**package);
    std::vector<campaign::Problem> found = (*package)->warnings;
    found.insert(found.end(), script.problems.begin(), script.problems.end());
    if (std::ranges::any_of(found, [](const campaign::Problem& p) { return !p.warning; })) {
        return not_playable(name, std::move(found), german);
    }
    const campaign::Campaign& c = (*package)->campaign;
    CommandResult out;
    out.data = {{"id", c.id},
                {"version", c.version},
                {"title", (*package)->texts.find(c.title, language)},
                {"stations", std::to_string(c.stations.size())},
                {"warnings", std::to_string(found.size())},
                {"sha256", (*package)->sha256}};
    std::string warnings;
    for (const campaign::Problem& p : found) {
        out.text += told(p, german);
        warnings +=
            std::format("{}{{\"file\": {}, \"line\": {}, \"station\": {}, \"text\": {}}}", warnings.empty() ? "" : ", ",
                        json_quote(p.file), p.line, json_quote(p.station), json_quote(german ? p.text_de : p.text));
    }
    out.text += about_script(**package, script, german);
    out.text +=
        german ? "Die Kampagne ist spielbar. Drei Dinge sieht erst das Spiel mit seinen Daten: ob ein Sternname zu "
                 "breit ist, ob\neine Seite der Anleitung zu lang ist und ob es den Stern in der Galaxie gibt.\n"
               : "The campaign can be played. Three things only the game with its data can tell: whether the name of "
                 "a star is too wide,\nwhether a page of the guide is too long, and whether the galaxy has the "
                 "star.\n";
    const std::string* text = campaign::script_of(**package);
    const std::string of_script =
        text == nullptr
            ? std::string{"null"}
            : std::format(
                  "{{\"bytes\": {}, \"events\": {}, \"trials\": {}, \"cut_short\": {}, \"turns_left_out\": {}, "
                  "\"most_instructions\": {}}}",
                  text->size(), json_list(script.events), script.trials, script.cut_short, script.turns_left_out,
                  script.instructions);
    out.json_data = std::format(
        "{{\"id\": {}, \"version\": {}, \"title\": {}, \"stations\": {}, \"sha256\": {}, \"script\": {}, "
        "\"warnings\": [{}]}}",
        json_quote(c.id), json_quote(c.version), json_quote((*package)->texts.find(c.title, language)),
        c.stations.size(), json_quote((*package)->sha256), of_script, warnings);
    return out;
}

// The `campaign format` command.
CommandResult run_campaign_format(const CommandContext& ctx) {
    static constexpr OptionSpec kOptions[] = {{"--check", false}};
    Args args;
    if (std::string error = parse_args(ctx.args, kOptions, args); !error.empty()) {
        return usage_error(std::move(error));
    }
    if (args.positional.size() != 1) {
        return usage_error("expected one campaign: campaign format FILE [--check]");
    }
    const std::string name{args.positional[0]};
    const bool look_only = args.has("--check");
    const auto folder = folder_of(name);
    if (!folder) {
        return folder.error();
    }
    auto opened = editor::Storage::open(*folder, std::nullopt);
    if (!opened) {
        return failure("bad-campaign", campaign::sentences_of(opened.error()));
    }
    editor::Document& document = opened->document;
    // The lines of the mistakes are those of the files as this command leaves them.
    std::vector<editor::Finding> findings = look_only ? document.check() : std::vector<editor::Finding>{};
    document.tidy();
    const std::vector<std::string> changed = opened->storage.unsaved(document);
    if (look_only && !changed.empty()) {
        std::string all;
        for (const std::string& file : changed) {
            all += (all.empty() ? "" : ", ") + file;
        }
        // Who only looks would else have to let the files be written to hear of the mistakes.
        std::string found;
        for (const editor::Finding& f : findings) {
            found += "\n" + told(f.problem, false);
            found.pop_back();
        }
        return failure("not-tidy", std::format("{}: not in the layout of this command: {}{}", name, all, found));
    }
    if (!look_only) {
        if (const auto saved = opened->storage.save(document, editor::now());
            saved.state != editor::SaveResult::State::saved) {
            return failure("io", std::format("{}: {}", name, saved.why.en));
        }
        findings = document.check();
    }

    CommandResult out;
    std::string problems;
    std::size_t mistakes = 0;
    for (const editor::Finding& f : findings) {
        const campaign::Problem& p = f.problem;
        mistakes += p.warning ? std::size_t{0} : std::size_t{1};
        problems += std::format(
            "{}{{\"warning\": {}, \"file\": {}, \"line\": {}, \"station\": {}, \"place\": {}, \"text\": {}}}",
            problems.empty() ? "" : ", ", p.warning, json_quote(p.file), p.line, json_quote(p.station),
            json_quote(editor::path_text(f.at)), json_quote(p.text));
    }
    const std::vector<std::string> files = document.file_names();
    out.data = {{"campaign", name},
                {"files", std::to_string(files.size())},
                {"changed", std::to_string(changed.size())},
                {"mistakes", std::to_string(mistakes)},
                {"warnings", std::to_string(findings.size() - mistakes)}};
    for (const std::string& file : changed) {
        out.text += std::format("written: {}\n", file);
    }
    for (const editor::Finding& f : findings) {
        out.text += told(f.problem, false);
    }
    out.json_data = std::format("{{\"campaign\": {}, \"files\": {}, \"changed\": {}, \"problems\": [{}]}}",
                                json_quote(name), json_list(files), json_list(changed), problems);
    return out;
}

}  // namespace

void register_campaign_commands(Tool& tool) {
    tool.add({.area = "campaign",
              .action = "check",
              .summary = "whether the game can play a campaign, and every mistake with file and line",
              .usage = "FOLDER [--language en|de]",
              .examples =
                  "  openmoo2-tool campaign check my-campaign\n"
                  "  openmoo2-tool campaign check my-campaign --language de\n"
                  "Reads only and changes nothing. Ends with 1 when there is a mistake; with warnings alone the\n"
                  "campaign can be played.\n",
              .run = run_campaign_check});
    tool.add({.area = "campaign",
              .action = "format",
              .summary = "write the files of a campaign tidily, without changing what they say",
              .usage = "FILE [--check]",
              .examples = "  openmoo2-tool campaign format my-campaign\n"
                          "  openmoo2-tool campaign format my-campaign/campaign.json --check\n"
                          "FILE is the folder of the campaign or its campaign.json; the files of texts belong to it.\n"
                          "The order, the notes and what this version does not know stay. A second time changes\n"
                          "nothing. --check writes nothing and ends with 1 when a file is not tidy.\n"
                          "What the game finds wrong in the campaign is told with file and line.\n",
              .run = run_campaign_format});
}

}  // namespace openmoo2::cli
