// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Why a file could not be written, for the author in both languages (core/safe_file.hpp says it for the log). Each
// reason asks for something else: a full disk, a file that is open elsewhere, one that nobody may read.
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

inline Words file_words(std::string_view name, FileProblem problem, std::size_t bytes) {
    std::string en = std::format("{}: {}", name, file_problem_text(problem, bytes));
    switch (problem) {
        case FileProblem::write:
            en += ". Is the disk full, or is the folder locked?";
            break;
        case FileProblem::held:
            return {std::move(en), std::format("{}: Die Datei dort lässt sich nicht lesen, darum wird nichts "
                                               "überschrieben. Hat ein anderes Programm sie offen?",
                                               name)};
        case FileProblem::copy:
            return {std::move(en) + ". Is the disk full?",
                    std::format("{}: Von der Datei, die dort liegt, ließ sich keine Kopie behalten, darum wird nichts "
                                "überschrieben. Ist der Datenträger voll?",
                                name)};
        case FileProblem::replace:
            en += ". Is it write-protected, or open in another program?";
            break;
    }
    const bool full = problem == FileProblem::write;
    return {std::move(en),
            full ? std::format("{}: {} Bytes lassen sich nicht schreiben. Ist der Datenträger voll, oder ist der "
                               "Ordner gesperrt?",
                               name, bytes)
                 : std::format("{}: Die Datei lässt sich nicht ersetzen. Ist sie schreibgeschützt, oder hat ein "
                               "anderes Programm sie offen?",
                               name)};
}

}  // namespace openmoo2::editor
