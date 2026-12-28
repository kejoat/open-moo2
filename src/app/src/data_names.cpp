// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/data_names.hpp"

#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/map_values.hpp"

namespace openmoo2::app {

// The language of the open data; English without any.
DataLanguage names_language(const Session& session) {
    return session.assets ? static_cast<DataLanguage>(session.assets->language()) : DataLanguage::english;
}

// A name of the player's data (font codes) as UTF-8.
std::string data_name(const Session& session, std::string_view codes) {
    return render::font_text_to_utf8(codes, names_language(session));
}

// The data's language, else the one of the program.
unsigned unit_language(const Session& session) {
    constexpr unsigned kGerman = 1;
    if (session.assets) {
        return session.assets->language();
    }
    return session.language == Language::german ? kGerman : 0U;
}

int date_shift(const Session& session) noexcept {
    if (!session.campaign || !session.campaign->package) {
        return session.replay_date_shift;
    }
    const campaign::Station* const map = session.campaign->package->campaign.station(session.campaign->run.station);
    return map != nullptr ? map->map.date - campaign::kUsualDate : 0;
}

// Dates for our own texts.
std::string stardate_text(const Session& session, std::int64_t stardate_x10) {
    return stardate_text(session, stardate_x10, date_shift(session));
}
std::string stardate_text(const Session& session, std::int64_t stardate_x10, int shift) {
    return ui::stardate_words(stardate_x10 + shift, unit_language(session));
}

}  // namespace openmoo2::app
