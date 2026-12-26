// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Reading the members of a JSON object out of a package: every function tells what is wrong with file and line and goes
// on, so that an author sees all mistakes at once.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/json.hpp"
#include "openmoo2/package/problem.hpp"

namespace openmoo2::package {

class Fields {
public:
    Fields(std::string_view file, std::vector<Problem>& problems) : file_(file), problems_(problems) {}

    void mistake(std::uint32_t line, std::string en, std::string de) const;
    void warning(std::uint32_t line, std::string en, std::string de) const;

    // The whole file as one object, or null after a mistake.
    [[nodiscard]] const JsonValue* object_of(const JsonParseResult& parsed) const;
    [[nodiscard]] bool object(const JsonValue& v, std::string_view name) const;
    // Every member that is not in `known`: a mistake, or a warning in a file of a newer format.
    void only(const JsonValue& v, std::string_view name, std::span<const std::string_view> known) const;
    [[nodiscard]] const JsonValue* need(const JsonValue& v, std::string_view name) const;
    // A line of text without signs that cannot be seen; empty after a mistake.
    [[nodiscard]] std::string text(const JsonValue& v, std::string_view name, std::size_t longest) const;
    [[nodiscard]] std::string text_name(const JsonValue& v, std::string_view name) const;
    // The items of a list; none after a mistake or when it is absent and may be.
    [[nodiscard]] std::span<const JsonValue> list(const JsonValue& v, std::string_view name, std::size_t least,
                                                  std::size_t most) const;

    // The words "format" and "format_version" of the main file. False = this program cannot read the file.
    bool format(const JsonValue& v, std::string_view wanted, int major, int minor);

private:
    std::string file_;
    std::vector<Problem>& problems_;
    bool newer_ = false;  // a newer minor version: members nobody knows are only warnings
};

}  // namespace openmoo2::package
