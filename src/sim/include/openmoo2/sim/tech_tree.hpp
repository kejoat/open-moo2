#pragma once
// The tech tree numbers the research screen (and later the research rules, #121) need: per research field its cost,
// next field and tier, per app its field, the five column tables of the research box (docs/re/research.md,
// docs/re/research-screen.md). Built from data/rules/<set>/techtree.rules; plain data, no I/O.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kTechFields = 83;   // research fields 0..82 (0 = none, 0x4B..0x52 repeatable)
inline constexpr std::size_t kTechApps = 212;    // applications (concrete techs) 0..211
inline constexpr std::size_t kAppsPerField = 4;  // a field offers at most four apps
inline constexpr std::size_t kResearchColumns = 8;
inline constexpr std::int32_t kUnusedField = 0x4A;  // a field no chain reaches; its apps are never listed

struct TechTree {
    std::array<std::int32_t, kTechFields> cost{};  // research points
    std::array<std::int32_t, kTechFields> next{};  // next field of the chain, 0 = end
    std::array<std::int32_t, kTechFields> tier{};
    std::array<std::int32_t, kTechApps> app_field{};            // 0 = start tech, -1 = never researchable
    std::array<std::int32_t, kTechApps> app_flag{};             // 1 = also available when tactical combat is off
    std::array<std::int32_t, kResearchColumns> chain_start{};   // first field of the chain of column 1..8 (index 0..7)
    std::array<std::int32_t, kResearchColumns> column_order{};  // column (1..8) shown at screen position 0..7
    std::array<std::int32_t, 6> special_fields{};               // fields that always give every app
    std::int32_t first_repeat_field = 0;
    std::int32_t repeat_step = 0;
    // The apps of each field in slot order: ascending app id, built like the original's start-up code (apps of field 0,
    // never-researchable apps and the unused field are skipped); 0 = empty slot.
    std::array<std::array<std::uint16_t, kAppsPerField>, kTechFields> field_apps{};

    [[nodiscard]] bool is_repeatable(std::int32_t field) const noexcept { return field >= first_repeat_field; }
    [[nodiscard]] bool is_special(std::int32_t field) const noexcept;

    // Reads and validates every techtree.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<TechTree, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
