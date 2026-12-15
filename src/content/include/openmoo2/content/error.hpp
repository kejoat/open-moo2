// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Error of the importer: a stable code (the tool prints it in --json mode) plus a message with the values involved.
//
// Codes: source-not-found, disc-image-unsupported, no-game-data, no-source-found, unknown-edition, io-error,
//        verify-failed, target-inside-source, no-manifest, bad-manifest, disc-image-invalid, archive-invalid,
//        archive-unsupported (official patch archives, issue #63), patch-only-source.
#include <stdexcept>
#include <string>
#include <utility>

namespace openmoo2::content {

class ImportError : public std::runtime_error {
public:
    ImportError(std::string code, const std::string& message) : std::runtime_error(message), code_(std::move(code)) {}
    [[nodiscard]] const std::string& code() const noexcept { return code_; }

private:
    std::string code_;
};

}  // namespace openmoo2::content
