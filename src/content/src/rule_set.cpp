#include "openmoo2/content/rule_set.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

namespace openmoo2::content {
namespace {

Expected<std::vector<RuleFile>, std::string> read_folder(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) {
        return Unexpected{"rule set folder not found: " + dir.string()};
    }
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.is_regular_file() && e.path().extension() == ".rules") {
            files.push_back(e.path());
        }
    }
    if (ec) {
        return Unexpected{"cannot list " + dir.string() + ": " + ec.message()};
    }
    if (files.empty()) {
        return Unexpected{"no *.rules file in " + dir.string()};
    }
    std::sort(files.begin(), files.end());
    std::vector<RuleFile> out;
    for (const auto& f : files) {
        std::ifstream in(f, std::ios::binary);
        if (!in) {
            return Unexpected{"cannot open " + f.string()};
        }
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto parsed = RuleFile::parse(text, f.filename().string());
        if (!parsed) {
            return Unexpected{dir.string() + ": " + parsed.error()};
        }
        out.push_back(std::move(*parsed));
    }
    return out;
}

}  // namespace

Expected<RuleFile, std::string> load_rule_set(const std::filesystem::path& root, std::string_view base,
                                              const std::vector<std::string>& overlays) {
    auto base_files = read_folder(root / std::string(base));
    if (!base_files) {
        return Unexpected{base_files.error()};
    }
    RuleFile merged;
    for (const auto& f : *base_files) {
        if (!f.extends.empty()) {
            return Unexpected{"'" + f.ruleset + "' in " + std::string(base) + " is an overlay (extends " + f.extends +
                              "), not a base file"};
        }
        auto added = merged.add_base(f);
        if (!added) {
            return Unexpected{added.error()};
        }
    }
    merged.ruleset = std::string(base);
    for (const auto& name : overlays) {
        auto files = read_folder(root / name);
        if (!files) {
            return Unexpected{files.error()};
        }
        for (const auto& f : *files) {
            auto applied = merged.apply_overlay(f);
            if (!applied) {
                return Unexpected{"overlay set '" + name + "': " + applied.error()};
            }
        }
    }
    return merged;
}

Expected<sim::GalaxyRules, std::string> load_galaxy_rules(const std::filesystem::path& root, std::string_view base,
                                                          const std::vector<std::string>& overlays) {
    auto set = load_rule_set(root, base, overlays);
    if (!set) {
        return Unexpected{set.error()};
    }
    return sim::GalaxyRules::from_rule_file(*set);
}

}  // namespace openmoo2::content
