// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whether the game's start has to say that its English texts are older than 1.31 (texts_notice.hpp).
#include "openmoo2/app/texts_notice.hpp"

#include "openmoo2/content/warnings.hpp"

namespace openmoo2::app {

std::optional<std::string> game_start_texts_notice(const std::filesystem::path& data_dir, bool classic,
                                                   DataLanguage played, Language words) {
    if (!classic) {
        return std::nullopt;
    }
    return content::peek_classic_texts_warning(
        data_dir, words == Language::german ? content::UiLanguage::de : content::UiLanguage::en, played);
}

}  // namespace openmoo2::app
