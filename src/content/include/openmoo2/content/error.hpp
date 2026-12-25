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
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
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

// A name in a file can have any length, a window has not (#1115): so many letters of a value and of the English
// sentence, which holds the values. With them the advice below still fits into the import window (10 lines of 98
// letters). The middle of a longer one is left out.
inline constexpr std::size_t kMostValueLetters = 300;
inline constexpr std::size_t kMostSentenceLetters = 500;

// The text in at most so many letters. In a longer one the user's home folder reads "~": the log would not know the
// half that a cut leaves of it.
[[nodiscard]] std::string fitting(std::string_view text, std::size_t most = kMostSentenceLetters);

// Every failure of finding, preparing and importing data.
class ImportError : public std::runtime_error {
public:
    ImportError(std::string code, const std::string& message, std::string key = {}, std::vector<std::string> args = {});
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
