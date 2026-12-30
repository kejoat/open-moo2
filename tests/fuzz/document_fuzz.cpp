// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the document of the campaign editor (#1498): what can be read is written so that it reads the
// same, a second writing changes nothing, and commands undone lead back to the same bytes. An input is a campaign.json
// and, behind a byte 0, a file of texts. Seeds: those of fuzz_campaign.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../editor/random_commands.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/chart_check.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/plain_words.hpp"
#include "openmoo2/editor/show_me.hpp"

namespace {

using namespace openmoo2;

void must(bool holds) {
    if (!holds) {
        __builtin_trap();
    }
}

// Any JSON, a campaign or not.
void write_and_read(std::string_view text) {
    const JsonParseResult read = parse_json(text);
    if (!read.value) {
        return;
    }
    const std::string tidy = write_json(*read.value);
    const JsonParseResult again = parse_json(tidy);
    must(again.value && same_json(*again.value, *read.value) && write_json(*again.value) == tidy);
    const JsonParseResult lines = parse_json(write_json_lines(*read.value));
    must(lines.value && same_json(*lines.value, *read.value));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    write_and_read(text);
    const std::string_view main = text.substr(0, text.find('\0'));
    campaign::PackageFiles files{{{"campaign.json", std::string{main}}}};
    if (main.size() < text.size()) {
        files.files.emplace_back("text/en.json", std::string{text.substr(main.size() + 1)});
    }
    auto document = editor::Document::open(files);
    if (!document) {
        must(!document.error().empty());
        return 0;
    }
    must(document->files().files == files.files);
    const std::vector<editor::Finding> found = document->check();
    for (const editor::Finding& f : found) {
        must(f.at.empty() || document->find(f.at) != nullptr);
        must(!editor::plain_words(f.problem, true).empty());
    }
    // The list of mistakes and gaps: whatever a file says, each of them leads to a station there is, or to a file.
    const editor::Chart chart = editor::read_chart(*document);
    const auto no_galaxy = [](const editor::Plan&) -> const editor::GalaxyFacts* { return nullptr; };
    for (const editor::Point& p : editor::points_of(*document, chart, found, {}, no_galaxy)) {
        const editor::Target target = editor::target_of(*document, chart, [](std::string_view) { return true; }, p);
        using Where = editor::Target::Where;
        const bool of_campaign =
            target.where == Where::campaign || target.where == Where::way || target.where == Where::texts;
        must(target.where == Where::file || of_campaign || chart.find(target.station) != nullptr);
        must(!p.text.en.empty() && !p.text.de.empty());
    }
    std::uint64_t start = size;
    for (std::size_t i = 0; i < main.size() && i < 4096; ++i) {
        start = start * 31 + data[i];
    }
    test::RandomCommands random{start};
    for (int i = 0; i < 20; ++i) {
        std::vector<editor::Command> commands;
        for (std::size_t n = random.number(3) + 1; n > 0; --n) {
            commands.push_back(random.command(*document));
        }
        (void)document->change("step", std::move(commands));
    }
    const campaign::PackageFiles changed = document->files();
    must(campaign::fault_of_files(changed).empty());
    must(static_cast<bool>(editor::Document::open(changed)));
    while (document->undo()) {
    }
    must(document->files().files == files.files);
    while (document->redo()) {
    }
    must(document->files().files == changed.files);
    for (const std::string& station : editor::ids_of(*document, editor::IdKind::station)) {
        (void)editor::rename_id(*document, editor::IdKind::station, {}, station, "another");
        for (const std::string& empire : editor::ids_of(*document, editor::IdKind::empire, station)) {
            (void)editor::rename_id(*document, editor::IdKind::empire, station, empire, "someone");
        }
        break;
    }
    return 0;
}
