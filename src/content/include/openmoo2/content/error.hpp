// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Error of the importer: a stable code (the tool prints it in --json mode) plus a message with the values involved.
//
// Codes: source-not-found, disc-image-unsupported, no-game-data, no-source-found, unknown-edition, io-error,
//        verify-failed, target-inside-source, target-not-ours (issue #319), no-manifest, bad-manifest,
//        disc-image-invalid, archive-invalid, archive-unsupported (official patch archives, issue #63),
//        patch-only-source, damaged-files (issue #292).
//
// The message is English (the tool prints it). Errors a screen shows also carry a `key` and the values (`args`) the
// sentence is made of, so a screen can say the same thing in its own language (message_text.hpp, issue #292).
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace openmoo2::content {

// A sentence of the importer in a form that can be turned into any language: the English text, a key that names the
// sentence and the values that go into it ("{0}", "{1}" ... of the template).
struct Message {
    std::string key{};
    std::vector<std::string> args{};
    std::string text{};            // English
    std::vector<Message> inner{};  // sentences that go into this one as "{n}" after the plain values (see message_text)
};

// Every failure of finding, preparing and importing data.
class ImportError : public std::runtime_error {
public:
    ImportError(std::string code, const std::string& message, std::string key = {}, std::vector<std::string> args = {})
        : std::runtime_error(message), code_(std::move(code)), key_(std::move(key)), args_(std::move(args)) {}
    // Stable id of the failure kind, the values of the sentence, and the sentence with both.
    [[nodiscard]] const std::string& code() const noexcept { return code_; }
    [[nodiscard]] const std::string& key() const noexcept { return key_; }  // "" = no translation, use what()
    [[nodiscard]] const std::vector<std::string>& args() const noexcept { return args_; }
    [[nodiscard]] Message message() const { return {key_, args_, what()}; }

private:
    std::string code_;
    std::string key_;
    std::vector<std::string> args_;
};

}  // namespace openmoo2::content
