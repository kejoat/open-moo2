// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Why a file could not be written, for the author in both languages (core/safe_file.hpp says it for the log).
#include <cstddef>
#include <format>
#include <string_view>

#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

inline Words file_words(std::string_view name, FileProblem problem, std::size_t bytes) {
    const bool full = problem == FileProblem::write;
    return {std::format("{}: {}", name, file_problem_text(problem, bytes)),
            full ? std::format("{}: {} Bytes lassen sich nicht schreiben. Ist der Datenträger voll, oder ist der "
                               "Ordner gesperrt?",
                               name, bytes)
                 : std::format("{}: Die Datei lässt sich nicht ersetzen. Ist sie schreibgeschützt, oder hat ein "
                               "anderes Programm sie offen?",
                               name)};
}

}  // namespace openmoo2::editor
