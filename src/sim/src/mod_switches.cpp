// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The switches of mods over the player's own choice (mod_switches.hpp).
#include "openmoo2/sim/mod_switches.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::sim {
namespace {

bool same_line(std::string_view a, std::string_view b) {
    return a == b || exclude_each_other(a, b);
}

// The line of `id` becomes what is wanted: `chosen` alone, or nothing when it is empty.
void set_line(std::vector<std::string>& enabled, std::string_view id, std::string_view chosen) {
    std::erase_if(enabled, [id](const std::string& e) { return same_line(e, id); });
    if (!chosen.empty()) {
        enabled.emplace_back(chosen);
    }
}

std::string_view wanted(const ModLine& line) {
    return line.on ? std::string_view{line.id} : std::string_view{};
}

// What is on there; empty = nothing.
std::string_view chosen_on(std::string_view id, const std::vector<std::string>& enabled) {
    const auto at = std::ranges::find_if(enabled, [id](const std::string& e) { return same_line(e, id); });
    return at == enabled.end() ? std::string_view{} : std::string_view{*at};
}

// "example.wide:opt.galaxy.shape_21_9" in its parts; an empty id = it cannot be read.
struct Against {
    std::string_view mod{}, id{};
    bool off = false;
};
Against read_against(std::string_view entry) {
    const std::size_t colon = entry.find(':');
    if (colon == std::string_view::npos) {
        return {};
    }
    Against out{.mod = entry.substr(0, colon), .id = entry.substr(colon + 1)};
    out.off = out.id.starts_with('-');
    out.id.remove_prefix(out.off ? 1 : 0);
    return out;
}

}  // namespace

bool mod_may_set(const RuleOptionDef& def) noexcept {
    return selectable_in(def, RuleMode::remake) && !earlier_shape(def.id);
}

std::vector<std::string_view> ids_of_line(std::string_view id) {
    std::vector<std::string_view> out;
    for (const RuleOptionDef& def : rule_option_registry()) {
        if (same_line(def.id, id)) {
            out.push_back(def.id);
        }
    }
    return out;
}

const ModLine* ModSwitches::line_of(std::string_view id) const noexcept {
    const auto at = std::ranges::find_if(lines_, [id](const ModLine& line) { return same_line(line.id, id); });
    return at == lines_.end() ? nullptr : &*at;
}

bool ModSwitches::as_wanted(const ModLine& line, const std::vector<std::string>& enabled) {
    return chosen_on(line.id, enabled) == wanted(line);
}

std::vector<std::string> ModSwitches::over(std::vector<std::string> own) const {
    for (const ModLine& line : lines_) {
        set_line(own, line.id, wanted(line));
    }
    std::ranges::sort(own);
    return own;
}

std::vector<std::string> ModSwitches::begin(std::vector<std::string> own) {
    std::ranges::sort(own);
    ground_ = own;
    return over(std::move(own));
}

void ModSwitches::reset_galaxy() {
    std::erase_if(ground_, [](const std::string& id) { return galaxy_setting_of(id) != nullptr; });
}

std::vector<std::string> ModSwitches::own(const std::vector<std::string>& enabled) const {
    std::vector<std::string> out = enabled;
    for (const ModLine& line : lines_) {
        set_line(out, line.id, chosen_on(line.id, ground_));
    }
    std::ranges::sort(out);
    return out;
}

std::vector<std::string> ModSwitches::against(const std::vector<std::string>& enabled,
                                              const std::vector<std::string>& before) const {
    std::vector<std::string> out;
    std::ranges::copy_if(before, std::back_inserter(out), [this](const std::string& entry) {
        const Against a = read_against(entry);
        const ModLine* const line = a.id.empty() ? nullptr : line_of(a.id);
        return !a.id.empty() && (line == nullptr || line->mod != a.mod);
    });
    for (const ModLine& line : lines_) {
        if (!as_wanted(line, enabled)) {
            const std::string_view now = chosen_on(line.id, enabled);
            out.push_back(now.empty() ? std::format("{}:-{}", line.mod, line.id) : std::format("{}:{}", line.mod, now));
        }
    }
    if (out.size() > kMostAgainst) {
        out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(kMostAgainst));
    }
    return out;
}

std::vector<std::string> ModSwitches::with_against(std::vector<std::string> enabled,
                                                   const std::vector<std::string>& against) const {
    for (const std::string& entry : against) {
        const Against a = read_against(entry);
        const ModLine* const line = line_of(a.id);
        const RuleOptionDef* const def = find_rule_option(rule_option_registry(), a.id);
        if (line == nullptr || line->mod != a.mod || def == nullptr || !mod_may_set(*def)) {
            OPENMOO2_LOG_DEBUG("sim", "switches of mods: the entry {} says nothing now", log::untrusted(entry));
            continue;
        }
        set_line(enabled, a.id, a.off ? std::string_view{} : a.id);
    }
    std::ranges::sort(enabled);
    return enabled;
}

}  // namespace openmoo2::sim
