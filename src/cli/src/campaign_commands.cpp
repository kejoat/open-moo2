// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/cli/campaign_commands.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "cli_common.hpp"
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
    fs::path folder = path_from_text(name);
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) {
        if (folder.filename() != "campaign.json") {
            return usage_error(std::format("{}: name the folder of the campaign or its campaign.json", name));
        }
        folder = folder.has_parent_path() ? folder.parent_path() : fs::path{"."};
    }
    if (!fs::exists(folder / "campaign.json", ec)) {
        return failure("file-not-found", std::format("{}: there is no campaign.json", name));
    }
    auto opened = editor::Storage::open(folder, std::nullopt);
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
        return failure("not-tidy", std::format("{}: not in the layout of this command: {}", name, all));
    }
    if (!look_only) {
        if (const auto saved = opened->storage.save(document, editor::now());
            saved.state != editor::SaveResult::State::saved) {
            return failure("io", std::format("{}: {}", name, saved.why.en));
        }
        findings = document.check();
    }

    CommandResult out;
    std::string told, problems;
    std::size_t mistakes = 0;
    for (const editor::Finding& f : findings) {
        const campaign::Problem& p = f.problem;
        mistakes += p.warning ? std::size_t{0} : std::size_t{1};
        told += std::format("{}: {}\n", p.warning ? "warning" : "mistake", p.sentence());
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
    out.text += told;
    out.json_data = std::format("{{\"campaign\": {}, \"files\": {}, \"changed\": {}, \"problems\": [{}]}}",
                                json_quote(name), json_list(files), json_list(changed), problems);
    return out;
}

}  // namespace

void register_campaign_commands(Tool& tool) {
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
