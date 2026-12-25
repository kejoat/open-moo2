// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The error of the importer (error.hpp): its texts in a length that a window has room for.
#include "openmoo2/content/error.hpp"

#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::content {

std::string fitting(std::string_view text, std::size_t most) {
    if (text.size() <= most) {
        return std::string{text};
    }
    return shortened(crash::hide_home_folder(text, crash::home_folder()), most);
}

ImportError::ImportError(std::string code, const std::string& message, std::string key, std::vector<std::string> args)
    : std::runtime_error(fitting(message)), code_(std::move(code)), key_(std::move(key)), args_(std::move(args)) {
    for (std::string& value : args_) {
        value = fitting(value, kMostValueLetters);
    }
}

}  // namespace openmoo2::content
