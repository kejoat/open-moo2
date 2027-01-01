// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/data_names.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/names.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/map_values.hpp"

namespace openmoo2::app {

// The language of the open data; English without any.
DataLanguage names_language(const Session& session) {
    return session.assets ? static_cast<DataLanguage>(session.assets->language()) : DataLanguage::english;
}

// Our own lines between texts of the data; the messages of the turn choose the same way (ui::summary_texts).
Language list_language(const Session& session) {
    if (!session.assets) {
        return session.language;
    }
    return names_language(session) == DataLanguage::german ? Language::german : Language::english;
}

// The data's own name of a race, in its codes; empty without data.
std::string people_name(const Session& session, std::uint8_t picture) {
    constexpr std::size_t kRaceNameString = 645;  // of the texts of the data, one for each race (new_game.cpp)
    if (!session.assets) {
        return {};
    }
    if (const auto texts = session.assets->data_e_strings()) {
        if (const auto people = (*texts)->at(kRaceNameString + picture)) {
            return std::string{*people};
        }
    }
    return {};
}

// A name of the player's data (font codes) as UTF-8.
std::string data_name(const Session& session, std::string_view codes) {
    return render::font_text_to_utf8(codes, names_language(session));
}

std::optional<DataLanguage> names_written(const Session& session) {
    if (session.game_is_classic() || session.names_unknown) {
        return std::nullopt;
    }
    return session.names_in ? session.names_in : session.assets ? std::optional{names_language(session)} : std::nullopt;
}

std::optional<DataLanguage> names_in_save(const save::Sidecar& beside, std::string_view origin,
                                          const campaign::Run* run) {
    // The recording of a game that was taken over from the original says only who took it over.
    if (beside.names_language || beside.names_unknown || beside.replay.empty() || origin != save::kOriginNewGame) {
        return beside.names_unknown ? std::nullopt : beside.names_language;
    }
    // Ruler and race come from the map before, the try before or the run it was begun again from.
    if (run != nullptr && (!run->results.empty() || run->attempts > 1 || run->again != 0)) {
        return std::nullopt;
    }
    // A save from before the mark, or one an older program has played on with.
    const auto read = parse_replay(beside.replay);
    if (!read) {
        return std::nullopt;  // the recorder says why
    }
    // One that was switched on later knows nothing of the time before it.
    constexpr std::uint32_t kFirstStardate = 35000;
    ReplayBytes image(read->record.tables.image_size, 0);
    if (!apply_replay_patch(image, read->record.start)) {
        return std::nullopt;
    }
    const auto begun = save::parse_save(image, "recording", read->record.tables.layout());
    if (!begun || save::full_stardate(*begun) != kFirstStardate) {
        return std::nullopt;
    }
    const std::uint32_t language = read->record.language;
    const bool one = std::ranges::all_of(read->record.entries, [language](const ReplayEntry& e) {
        const auto part = e.kind == ReplayEntry::Kind::program ? parse_replay_part(e.data) : std::nullopt;
        return !part || part->language == language;
    });
    return one && language < kDataLanguages ? std::optional{static_cast<DataLanguage>(language)} : std::nullopt;
}

void turn_names(save::SaveFile& game, DataLanguage from, DataLanguage to) {
    if (from != to) {
        save::change_names(game, [from, to](std::string_view name) { return render::turned_name(name, from, to); });
        // The name in a pending refit lives in the first four words of the old design.
        auto& words = game.campaign_marks.players;
        for (int slot = 0;; ++slot) {
            const auto first = static_cast<std::size_t>(sim::refit_mark(slot));
            if (first + sim::kRefitWords > words.size()) {
                break;
            }
            if (!words[first + sim::kRefitWords - 1]) {
                continue;
            }
            std::string name;
            for (std::size_t i = 0; i < 15; ++i) {
                const auto c = static_cast<char>(words[first + i / 4] >> (8 * (i % 4)));
                if (!c) {
                    break;
                }
                name.push_back(c);
            }
            name = render::turned_name(name, from, to);
            for (std::size_t i = 0; i < name.size(); ++i) {
                const auto shift = 8 * (i % 4);
                auto& word = words[first + i / 4];
                const std::uint32_t letter = static_cast<unsigned char>(name[i]);
                word = (word & ~(0xFFU << shift)) | (letter << shift);
            }
        }
    }
}

void turn_scouts(std::span<Scout> scouts, const save::SaveFile& game, DataLanguage from, DataLanguage to) {
    for (Scout& scout : scouts) {
        if (scout.ship < game.ships.size() && scout_name(game.ships[scout.ship].name) == scout.name) {
            scout.name = scout_name(render::turned_name(game.ships[scout.ship].name, from, to));
        }
    }
}

std::string turned_report(const std::string& report, DataLanguage from, DataLanguage to) {
    if (!is_lost_planet_box(report)) {
        return render::turned_name(report, from, to);
    }
    if (report[1] == kLeftSpies) {
        return report;  // a number, no names (#2216)
    }
    // Its bars are none of a name; the last one is a bar only in a save from before #2217.
    std::string names = report.substr(kLostPlanetHead);
    if (names.find('_') == std::string::npos) {
        names[names.find('|')] = '_';
    }
    return report.substr(0, kLostPlanetHead) + render::turned_name(names, from, to);
}

void turn_news(SeatNews& news, DataLanguage from, DataLanguage to) {
    for (NewsTold& told : news.news.items) {
        NewsNames& n = told.names;
        for (auto* name :
             {&n.subject_race, &n.second_race, &n.leader_of_empire, &n.leader_record, &n.star, &n.colony_star}) {
            if (*name) {
                **name = render::turned_name(**name, from, to);
            }
        }
        for (std::string& race : told.ranking) {
            race = render::turned_name(race, from, to);
        }
    }
    for (std::string& report : news.reports) {
        report = turned_report(report, from, to);
    }
}

void turn_saved_news(Session& session, std::optional<DataLanguage> from) {
    const DataLanguage to = names_language(session);
    if (!from || *from == to || !session.assets || session.program_is_classic()) {
        return;
    }
    for (auto& [empire, news] : session.far_news) {
        if (news) {
            auto turned = std::make_shared<SeatNews>(*news);
            turn_news(*turned, *from, to);
            news = std::move(turned);
        }
    }
}

void turn_fleet_names(campaign::Bag& bag, DataLanguage from, DataLanguage to) {
    for (auto* list : {&bag.ships, &bag.designs}) {
        for (auto& ship : *list) {
            ship.design.name = render::turned_name(ship.design.name, from, to);
        }
    }
}

void turn_loaded_game(Session& session, save::SaveFile& game) {
    const DataLanguage to = names_language(session);
    if (!session.names_in || !session.assets || session.program_is_classic()) {
        return;
    }
    const DataLanguage from = *session.names_in;
    session.names_in.reset();
    if (from == to) {
        return;
    }
    turn_scouts(session.scouts, game, from, to);
    turn_names(game, from, to);
    if (session.campaign) {
        auto map = std::make_shared<CampaignGame>(*session.campaign);
        turn_fleet_names(map->run.bag, from, to);
        turn_fleet_names(map->along, from, to);
        session.campaign = std::move(map);
    }
    for (WaitingWindows& w : session.loaded_windows) {
        for (ui::NewsStory& story : w.news) {
            story.intro = render::turned_name(story.intro, from, to);
            story.text = render::turned_name(story.text, from, to);
        }
        for (std::vector<std::string>* boxes : {&w.reports, &w.notices}) {
            for (std::string& box : *boxes) {
                box = turned_report(box, from, to);
            }
        }
    }
    OPENMOO2_LOG_INFO("app", "the names of the game are in the letters of the data language {}, now in those of {}",
                      data_language_word(from).code, data_language_word(to).code);
}

std::string shown_name(std::string name, const std::optional<save::Sidecar>& beside,
                       std::optional<DataLanguage> shown) {
    return shown && beside && beside->names_language ? render::turned_name(name, *beside->names_language, *shown)
                                                     : std::move(name);
}

std::optional<DataLanguage> names_shown(const Session& session) {
    return session.assets && session.program_is_remake() ? std::optional{names_language(session)} : std::nullopt;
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
