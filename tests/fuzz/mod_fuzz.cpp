// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for a mod of a stranger (#158): arbitrary bytes as the archive, as its main file, as its words, as
// its numbers and as its names must never crash or hit undefined behaviour. What is accepted changes only places the
// tables have, within their limits, and its lines are those a save takes; a name is one of a thing there is, no longer
// than its kind allows (#2490). Seeds: make_mod_seeds.py, none of them from anybody else.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/font_letters.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/formats/own_name.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/mods/mod.hpp"
#include "openmoo2/mods/order.hpp"
#include "openmoo2/package/archive.hpp"

namespace {

using namespace openmoo2;

// Three small tables of every shape instead of the program's.
const RuleFile& base() {
    static const RuleFile file = *RuleFile::parse(
        "openmoo2-rules 1\nruleset small\nvalue council.interval 25\ntable economy.building_cost 1 9\n"
        "0 60 150 100 200 150 200 60 100\ntable design.hull 3 2\n1 2\n3 4\n5 6\n",
        "small.rules");
    return file;
}
const sim::RuleLimits& limits() {
    static const sim::RuleLimits all{{"council.interval", {.rows = 1, .cols = 1, .lowest = 1, .highest = 1000}},
                                     {"economy.building_cost", {.rows = 1, .cols = 9, .lowest = 0, .highest = 30000}},
                                     {"design.hull", {.rows = 3, .cols = 2, .lowest = -5, .highest = 500}}};
    return all;
}

std::span<const std::uint8_t> bytes_of(std::string_view text) {
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

void read(std::vector<std::uint8_t> bytes) {
    const auto archive = package::Archive::read_bytes(mods::mod_format(), std::move(bytes), "fuzz");
    if (!archive) {
        (void)archive.error().sentence(Language::german);
        return;
    }
    for (const package::PackedFile& f : (*archive)->files()) {
        if (package::place_of(mods::mod_format(), f.name) == nullptr) {
            __builtin_trap();
        }
    }
    const mods::ReadMod result = mods::read_mod(**archive, base(), limits());
    for (const package::Problem& p : result.problems) {
        (void)p.sentence(Language::english);
    }
    if (package::has_mistake(result.problems) != (result.mod == nullptr)) {
        __builtin_trap();
    }
    if (!result.mod) {
        return;
    }
    // Beside an older mod that takes its place in turn when the seed names it in "replaces" (#2957).
    const auto older = std::make_shared<mods::Mod>(*result.mod);
    older->head.id = "example.older";
    older->replaces = {result.mod->head.id};
    const std::vector<std::shared_ptr<const mods::Mod>> wish{result.mod, result.mod, older};
    const mods::LoadOrder order = mods::load_order(wish);
    const mods::ChangedRules changed = mods::apply_mods(base(), wish, order.order, limits());
    for (const auto& [name, table] : changed.numbers.tables) {
        const sim::RuleLimit& limit = limits().find(name)->second;
        for (const std::int32_t v : table.values) {
            if (v < limit.lowest || v > limit.highest) {
                __builtin_trap();
            }
        }
    }
    for (const auto& [thing, name] : mods::own_names(wish, order.order, "en")) {
        const auto known = formats::named_thing(thing);
        if (!known || name.empty() || utf8_length(name) > known->kind->longest) {
            __builtin_trap();
        }
        for (std::size_t at = 0; at < name.size(); at += utf8_sign(std::string_view{name}.substr(at))) {
            const std::string_view sign = std::string_view{name}.substr(at);
            const auto drawn = font_sign(code_point(sign, utf8_sign(sign)));
            if (!drawn || static_cast<unsigned char>(drawn->front()) < ' ') {
                __builtin_trap();
            }
        }
    }
    const auto lines = rule_change_lines(base(), changed.numbers);
    const auto again = with_rule_changes(base(), lines);
    if (!rule_changes_fault(lines).empty() || !again || rule_set_hash(*again) != rule_set_hash(changed.numbers)) {
        __builtin_trap();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    read({input.begin(), input.end()});
    // As one file of a mod whose others are good.
    constexpr std::string_view kMain =
        R"({"format": "openmoo2-mod", "format_version": "1.0", "package": {"id": "a.b", "version": "1.0.0", "title": "t", )"
        R"("authors": [{"name": "n"}], "licence": "l", "languages": ["en"], "default_language": "en"}})";
    constexpr std::string_view kWords = R"({"t": "title"})", kNumbers = R"({"set": {"council.interval": 20}})";
    constexpr std::string_view kNames = R"({"building:7": "Yard"})";
    for (int part = 0; part < 4; ++part) {
        const std::vector<formats::ZipFile> files{
            {.name = "mod.json", .bytes = part == 0 ? input : bytes_of(kMain)},
            {.name = "text/en.json", .bytes = part == 1 ? input : bytes_of(kWords)},
            {.name = "rules/a.json", .bytes = part == 2 ? input : bytes_of(kNumbers)},
            {.name = "names/en.json", .bytes = part == 3 ? input : bytes_of(kNames)}};
        read(formats::write_stored_zip(files));
    }
    // As the lines of a save.
    std::vector<std::string> lines;
    std::string_view text(reinterpret_cast<const char*>(data), size);
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        lines.emplace_back(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    if (rule_changes_fault(lines).empty()) {
        if (const auto changed = with_rule_changes(base(), lines)) {
            (void)rule_set_hash(*changed);
        }
    }
    return 0;
}
