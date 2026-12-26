// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A program of before #1060 at work on the settings file, for the tests: the rules by which it read and wrote, with the
// settings, explanations and defaults of an example file it once wrote (tests/core/old_configs). For it every line with
// a '#' was a comment, and it added each setting it did not find, without a '#'.
#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::test {

class OlderProgram {
public:
    explicit OlderProgram(std::string_view example) {
        Lines comment;
        std::string section;
        std::string heading;
        Lines* about = nullptr;  // where the words below a section or a heading go
        for (const std::string& line : lines_of(example)) {
            if (line.starts_with('[')) {
                section = line;
                heading.clear();
                about = &about_[section];
            } else if (line.starts_with("# --- ")) {
                heading = line;
                about = &about_[heading];
            } else if (line.empty()) {
                if (about != nullptr) {
                    *about = comment;
                    about = nullptr;
                }
                comment.clear();
            } else if (const std::string name = name_of(line); name.empty()) {
                comment.push_back(line);
            } else {
                settings_.push_back({.name = name,
                                     .section = section,
                                     .heading = heading,
                                     .comment = std::move(comment),
                                     .line = line,
                                     .optional = line.starts_with('#')});
                comment.clear();
                about = nullptr;
            }
        }
    }

    // The file as it leaves it: what it does not find is added, and `changes` were made in its menus.
    [[nodiscard]] std::string save(const std::string& text,
                                   const std::map<std::string, std::string>& changes = {}) const {
        Lines file = lines_of(text);
        const bool blue_orange = std::ranges::find(file, "access_colour_sight = red_green") != file.end();
        for (std::size_t n = 0; n < settings_.size(); ++n) {
            const Setting& setting = settings_[n];
            const auto change = changes.find(setting.name);
            const std::string wanted = change != changes.end() ? setting.name + " = " + change->second : std::string{};
            if (const std::size_t at = last_line(file, setting, false); at != kNone) {
                if (!wanted.empty()) {
                    file[at] = wanted;
                }
                continue;
            }
            if (const std::size_t shown = last_line(file, setting, true); setting.optional && shown != kNone) {
                if (!wanted.empty()) {
                    file.insert(file.begin() + static_cast<std::ptrdiff_t>(shown) + 1, wanted);
                }
                continue;
            }
            std::string line = wanted.empty() ? setting.line : wanted;
            if (wanted.empty() && setting.name == "widescreen") {
                line = "widescreen = crisp";  // what a missing line meant
            } else if (wanted.empty() && blue_orange &&
                       (setting.name == "access_signs" || setting.name == "access_line_colours")) {
                line = setting.name + " = true";  // set by the colour sight
            }
            add(file, n, line);
        }
        std::string out;
        for (const std::string& line : file) {
            out += line + "\n";
        }
        return out;
    }

private:
    using Lines = std::vector<std::string>;
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    struct Setting {
        std::string name;
        std::string section;
        std::string heading;
        Lines comment;
        std::string line;
        bool optional = false;
    };

    static Lines lines_of(std::string_view text) {
        Lines out;
        while (!text.empty()) {
            const std::size_t end = std::min(text.find('\n'), text.size());
            out.emplace_back(text.substr(0, end));
            std::erase(out.back(), '\r');
            text.remove_prefix(std::min(end + 1, text.size()));
        }
        return out;
    }

    // "music_volume" of `music_volume = 7` and of `#music_volume = 7`; empty for every other line.
    static std::string name_of(std::string_view line) {
        line.remove_prefix(line.starts_with('#') ? 1 : 0);
        const std::string_view name = line.substr(0, line.find(' '));
        const bool is_name = !name.empty() && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == name.npos;
        line.remove_prefix(name.size());
        const std::size_t sign = std::min(line.find_first_not_of(' '), line.size());
        return is_name && line.substr(sign).starts_with('=') ? std::string{name} : std::string{};
    }

    static std::size_t last_line(const Lines& file, const Setting& setting, bool shown) {
        for (std::size_t i = file.size(); i-- > 0;) {
            if (file[i].starts_with('#') == shown && name_of(file[i]) == setting.name) {
                return i;
            }
        }
        return kNone;
    }

    // Behind the comment that follows line `at`.
    [[nodiscard]] std::size_t below(const Lines& file, std::size_t at) const {
        ++at;
        while (at < file.size() && file[at].starts_with('#') &&
               std::ranges::none_of(
                   settings_, [&](const Setting& s) { return s.optional && s.name == name_of(file[at]); })) {
            ++at;
        }
        return at;
    }

    // Behind the last line of the nearest setting before this one, as long as `same` holds.
    template <class Same>
    [[nodiscard]] std::size_t behind(const Lines& file, std::size_t n, Same same) const {
        while (n-- > 0 && same(settings_[n])) {
            const std::size_t line = last_line(file, settings_[n], false);
            const std::size_t shown = settings_[n].optional ? last_line(file, settings_[n], true) : kNone;
            if (line != kNone || shown != kNone) {
                return line == kNone ? shown + 1 : shown == kNone ? line + 1 : std::max(line, shown) + 1;
            }
        }
        return kNone;
    }

    void add(Lines& file, std::size_t n, const std::string& line) const {
        const Setting& setting = settings_[n];
        const auto in_section = [&](const Setting& s) { return s.section == setting.section; };
        const auto line_at = [&file](const std::string& text) {
            const auto at = std::ranges::find(file, text);
            return at == file.end() ? kNone : static_cast<std::size_t>(at - file.begin());
        };
        const bool heading_there =
            setting.heading.empty() || line_at(setting.heading) != kNone ||
            std::ranges::any_of(settings_, [&](const Setting& s) {
                return in_section(s) && s.heading == setting.heading &&
                       (last_line(file, s, false) != kNone || (s.optional && last_line(file, s, true) != kNone));
            });
        std::size_t at =
            behind(file, n, [&](const Setting& s) { return in_section(s) && s.heading == setting.heading; });
        if (at == kNone && !setting.heading.empty() && line_at(setting.heading) != kNone) {
            at = below(file, line_at(setting.heading));
        }
        if (at == kNone) {
            at = behind(file, n, in_section);
        }
        if (at == kNone && line_at(setting.section) != kNone) {
            at = below(file, line_at(setting.section));
        }
        Lines fresh;
        const auto words = [&](const std::string& title) {
            fresh.insert(fresh.end(), {std::string{}, title});
            const Lines& about = about_.at(title);
            fresh.insert(fresh.end(), about.begin(), about.end());
        };
        if (at == kNone) {
            at = file.size();
            words(setting.section);
        }
        if (!heading_there) {
            words(setting.heading);
        }
        fresh.emplace_back();
        fresh.insert(fresh.end(), setting.comment.begin(), setting.comment.end());
        fresh.push_back(line);
        file.insert(file.begin() + static_cast<std::ptrdiff_t>(at), fresh.begin(), fresh.end());
    }

    std::vector<Setting> settings_;
    std::map<std::string, Lines> about_;
};

}  // namespace openmoo2::test
