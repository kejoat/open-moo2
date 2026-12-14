#pragma once
// Rule sets on disk (docs/design/rule-tables.md): data/rules/<set>/*.rules. Classic = the base set `classic-1.31`
// alone; Modern = the base plus the chosen overlay sets in order. Files are only read, never written.
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"

namespace openmoo2::content {

inline constexpr std::string_view kClassicRuleSet = "classic-1.31";

// Reads every *.rules file of <root>/<base> (sorted by name) and applies the overlay sets <root>/<overlay> in order.
// Errors name the file, line and value.
[[nodiscard]] Expected<RuleFile, std::string> load_rule_set(const std::filesystem::path& root, std::string_view base,
                                                            const std::vector<std::string>& overlays = {});

// The galaxy generator values of a rule set (Classic when `overlays` is empty).
[[nodiscard]] Expected<sim::GalaxyRules, std::string> load_galaxy_rules(const std::filesystem::path& root,
                                                                        std::string_view base = kClassicRuleSet,
                                                                        const std::vector<std::string>& overlays = {});

}  // namespace openmoo2::content
