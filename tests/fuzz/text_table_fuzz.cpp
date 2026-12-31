// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the table of a campaign's texts that a translator sends back (#2515): whatever the file has, it
// is refused with a sentence, or what it changes is taken as a whole, the main language stays as it was, the campaign
// can still be played, and the table written after that says the same. An input is the file.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/text_table.hpp"

namespace {

using namespace openmoo2;

void must(bool holds) {
    if (!holds) {
        __builtin_trap();
    }
}

// A small campaign with two languages: a map with a named star, and its ending.
editor::Document campaign_of_ours() {
    constexpr std::string_view kMain = R"({
  "format": "openmoo2-campaign",
  "format_version": "1.0",
  "package": { "id": "own.fuzz", "version": "1.0.0", "title": "title", "authors": [{ "name": "A" }],
    "licence": "CC0-1.0", "languages": ["en", "de"], "default_language": "en" },
  "start": "map",
  "player": { "race": 5 },
  "nodes": [
    { "id": "map", "kind": "map", "title": "title",
      "galaxy": { "source": "generated", "seed": 7, "size": 0 },
      "empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer", "race": 10 }],
      "places": [{ "id": "gate", "star": 2, "name": "gate" }],
      "briefing": { "pages": [{ "text": "begin" }] },
      "goals": [{ "id": "last", "need": "required", "when": { "is": "turn_reached", "turn": 60 } }],
      "links": [{ "on": "won", "to": "end" }] },
    { "id": "end", "kind": "ending", "title": "end.title", "result": "victory", "epilogue": [{ "text": "end.text" }] }
  ]
})";
    constexpr std::string_view kEnglish =
        R"({ "title": "A name", "gate": "The Gate", "begin": "Go.", "end.title": "The end", "end.text": "Done." })";
    constexpr std::string_view kGerman = R"({ "title": "Ein Name", "begin": "Geh." })";
    auto document = editor::Document::open(campaign::PackageFiles{{{"campaign.json", std::string{kMain}},
                                                                   {"text/en.json", std::string{kEnglish}},
                                                                   {"text/de.json", std::string{kGerman}}}});
    must(document.has_value());
    return std::move(*document);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const editor::Document kOurs = campaign_of_ours();
    static const std::string kEnglish = kOurs.file_text("text/en.json"), kMain = kOurs.file_text("campaign.json");
    static const bool kPlayed = campaign::open_package(kOurs.files()).has_value();
    must(kPlayed);
    const auto taken = editor::read_table_file(kOurs, {reinterpret_cast<const char*>(data), size}, size % 2 != 0);
    if (!taken) {
        must(!taken.error().en.empty() && !taken.error().de.empty() && is_utf8(taken.error().en));
        return 0;
    }
    for (const auto& left : taken->left_out) {
        must(!left.why.en.empty() && !left.why.de.empty() && is_utf8(left.why.en) && left.line > 0);
    }
    must(taken->left >= taken->left_out.size());
    must((taken->texts == 0) == taken->commands.empty());
    editor::Document after = kOurs;
    if (!taken->commands.empty()) {
        must(after.change("take", taken->commands).has_value());
    }
    must(after.file_text("text/en.json") == kEnglish && after.file_text("campaign.json") == kMain);
    must(campaign::open_package(after.files()).has_value());
    // Written with either sign and read again: nothing is new in it.
    const editor::TextTable table = editor::read_text_table(after, editor::read_chart(after));
    for (const char separator : {',', ';'}) {
        const auto again = editor::read_table_file(after, editor::table_file(table, separator, separator == ';'));
        must(again.has_value() && again->texts == 0 && again->left == 0 && again->older == 0);
    }
    return 0;
}
