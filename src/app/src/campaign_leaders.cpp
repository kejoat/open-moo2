// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders in the bag, in the same box as a choice in the story (campaign_leaders.hpp).
#include "campaign_leaders.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "campaign_boxes.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/campaign/research.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/units.hpp"

namespace openmoo2::app {
namespace {

constexpr int kStatus = 0x39, kEmployer = 0x3A;
constexpr int kLines = static_cast<int>(ui::kTitledBoxLines), kHeader = 5, kFooter = 2;
constexpr int kLeft = 20, kTop = 42, kIndent = 20;  // as in ChoiceBoxScreen

}  // namespace

LeaderBox::LeaderBox(const Session& session, std::shared_ptr<const ui::NoticeBoxArt> art,
                     std::shared_ptr<const render::FontSet> fonts, const ui::LeadersTexts& texts,
                     campaign::LeaderChoice choice, sim::EconomyState state, int who, ui::BoxPlace place,
                     std::function<ui::Transition(std::vector<int>)> accept, std::function<ui::Transition()> leave)
    : session_(session),
      art_(std::move(art)),
      fonts_(std::move(fonts)),
      choice_(std::move(choice)),
      state_(std::move(state)),
      rules_(new_game_rules(session)),
      who_(who),
      unit_(texts.money_unit),
      accept_(std::move(accept)),
      leave_(std::move(leave)) {
    render::ParagraphStyle style;
    style.font = ui::kNoticeFont;
    style.outline_style = 0;
    pitch_ = render::layout_paragraph(*fonts_, style, "A", ui::kNoticeTextWidth).pitch;
    box_ = ui::titled_box_layout(kLines * pitch_ - 1, place);
    // Give the preview the same experience, employer and skills as an arrival.
    for (const auto& entry : choice_.rows) {
        const auto& l = entry.leader;
        std::string ship;
        if (entry.ship >= 0) {
            const auto& s = choice_.ships.at(static_cast<std::size_t>(entry.ship));
            const auto kind = s.kind == 1 ? say("Colony ship", "Kolonieschiff")
                            : s.kind == 2 ? say("Transport", "Transporter")
                            : s.kind == 4 ? say("Outpost ship", "Außenpostenschiff")
                                          : std::format("{} {}", say("Hull", "Größe"), s.design.hull);
            ship = std::format("{}{} {} - {} - {} {} XP", render::utf8_to_font_text("#"), entry.ship + 1,
                               s.design.name, kind, say("Crew", "Besatzung"), s.experience);
            if (l.number < 0) {
                cards_.push_back({std::move(ship), {}});
                continue;
            }
            ship += "\n";
        }
        const sim::CampaignOrder order{.kind = sim::CampaignOrderKind::bring_leader,
                                       .who = who,
                                       .number = l.number,
                                       .amount = l.experience,
                                       .skills = l.skills};
        sim::restore_bag_leader(state_.leaders, order, *rules_);
        state_.leaders.w8(l.number, kEmployer, who);
        const auto panel = save::offer_view(state_, rules_->economy, rules_->leaders, who, l.number);
        const auto& row = panel.row;
        std::string skills;
        for (const auto& skill : row.skills) {
            if (!skills.empty()) {
                skills += ", ";
            }
            const auto name = static_cast<std::size_t>(rules_->leaders.skills[skill.skill][4]);
            skills += texts.e_string(name) + " " + ui::leader_skill_value(rules_->leaders, skill.skill, skill.value);
        }
        const auto kind = entry.kind == 0 ? say("Ship officer", "Schiffsoffizier")
                                          : say("Colony leader", "Kolonieführer");
        cards_.push_back({ship + std::format("{}  -  {}  -  {} {}", row.name, kind, say("Level", "Stufe"), row.level + 1),
                          std::move(skills)});
    }
    refresh();
}

ui::Transition LeaderBox::handle(const ui::InputEvent& e) {
    using Type = ui::InputEvent::Type;
    using ui::Key;
    if (e.type == Type::key_down) {
        if (e.key == Key::escape) {
            return leave_();
        }
        if (e.key == Key::enter && !e.repeat) {
            return accept_(choice_.marked());
        }
        if (e.key == Key::space && !e.repeat) {
            toggle();
        } else if (e.key == Key::up && focus_ > 0) {
            --focus_;
            reveal();
        } else if (e.key == Key::down && focus_ + 1 < cards_.size()) {
            ++focus_;
            reveal();
        } else if (e.key == Key::left || e.key == Key::right) {
            turn(e.key == Key::right);
        }
    } else if (e.type == Type::mouse_wheel && e.wheel != 0) {
        turn(e.wheel < 0);
    } else if (e.type == Type::mouse_down && e.button == ui::MouseButton::left) {
        const auto close = art_ ? art_->close[0] : nullptr;
        if (close && render::Rect{box_.close_at.x, box_.close_at.y, close->size.w, close->size.h}.contains(e.pos)) {
            return leave_();
        }
        if (button(1).contains(e.pos)) {
            return accept_(choice_.marked());
        }
        if (button(0).contains(e.pos) || button(2).contains(e.pos)) {
            turn(button(2).contains(e.pos));
        } else {
            int y = top() + kHeader * pitch_;
            for (const auto& line : pages_[page_]) {
                if (line.option >= 0 && render::Rect{left(), y, ui::kNoticeTextWidth, pitch_}.contains(e.pos)) {
                    focus_ = static_cast<std::size_t>(line.option);
                    toggle();
                    break;
                }
                y += pitch_;
            }
        }
    }
    return ui::Transition::stay();
}

void LeaderBox::draw(ui::Surface& surface) {
    if (!art_) {
        return;
    }
    ui::draw_notice_frame_at(surface, *art_, box_);
    render::TextStyle style;
    style.font = ui::kNoticeFont;
    style.outline_style = 0;
    style.colours = ui::notice_text_ramp(*art_, surface, ui::kNoticeTextBaseMap);
    const bool fleet = !choice_.ships.empty();
    ui::draw_box_title(surface, *fonts_, style.colours, box_.at,
                       fleet ? say("What comes along?", "Was kommt mit?") : say("Who comes along?", "Wer kommt mit?"));
    const auto print = [&](int x, int y, std::string_view text) {
        render::draw_text(surface.pixels(), *fonts_, style, {x, y}, text, nullptr);
    };
    const auto used = choice_.counts();
    if (fleet) {
        print(left(), top(), std::format("{} {}/{}", say("Ships", "Schiffe"), choice_.ship_count(), choice_.ship_limit));
        print(left(), top() + pitch_, std::format("{} {}/{}", say("Leaders", "Anführer"), used[0] + used[1],
                                                 std::min(choice_.limit, choice_.places[0] + choice_.places[1])));
        print(left(), top() + 2 * pitch_, std::format("{} {}/{}   {} {}/{}", say("Officers", "Offiziere"),
              used[0], choice_.places[0], say("Colony", "Kolonie"), used[1], choice_.places[1]));
    } else {
        print(left(), top(), std::format("{}  {}/{}", say("Marked", "Markiert"), used[0] + used[1], choice_.limit));
        print(left(), top() + pitch_, std::format("{}  {}/{}", say("Ship officers", "Schiffsoffiziere"),
                                                  used[0], choice_.places[0]));
        print(left(), top() + 2 * pitch_, std::format("{}  {}/{}", say("Colony leaders", "Kolonieführer"),
                                                      used[1], choice_.places[1]));
    }
    if (pages_.size() > 1) {
        const auto page = std::format("{} {}/{}", say("Page", "Seite"), page_ + 1, pages_.size());
        print(left() + ui::kNoticeTextWidth - render::text_width(*fonts_, style, page), top(), page);
    }
    print(left(), top() + 3 * pitch_, say("The others wait in the bag.", "Die übrigen warten in der Tasche."));
    std::string hint = say("Click or Space to mark.", "Klick oder Leertaste zum Wählen.");
    if (blocked_) {
        const auto& row = choice_.rows[focus_];
        hint = row.available && (row.leader.number < 0 || choice_.places[row.kind] > 0)
                   ? say("No place. Unmark one first.", "Kein Platz. Erst abwählen.")
                   : say("Unavailable on this map.", "Auf dieser Karte nicht verfügbar.");
    }
    print(left(), top() + 4 * pitch_, hint);
    int y = top() + kHeader * pitch_;
    for (const auto& line : pages_[page_]) {
        if (line.option >= 0) {
            const auto i = static_cast<std::size_t>(line.option);
            if (line.first) {
                const auto& entry = choice_.rows[i];
                print(left(), y, entry.marked ? "X" : entry.available ? "o" : "-");
            }
            if (i == focus_) {
                print(left() - 10, y, render::utf8_to_font_text(">"));
            }
            print(left() + kIndent, y, line.text);
        }
        y += pitch_;
    }
    const auto label = [&](int index, const std::string& text) {
        const auto rect = button(index);
        print(rect.x + (rect.w - render::text_width(*fonts_, style, text)) / 2, rect.y, text);
    };
    if (page_ > 0) {
        label(0, say("< Back", "< Zurück"));
    }
    label(1, "Start (Enter)");
    if (page_ + 1 < pages_.size()) {
        label(2, say("Next >", "Weiter >"));
    }
}

std::string LeaderBox::say(std::string_view en, std::string_view de) const {
    return render::utf8_to_font_text(campaign_words(session_, en, de));
}

int LeaderBox::left() const { return box_.at.x + kLeft; }
int LeaderBox::top() const { return box_.at.y + kTop; }

render::Rect LeaderBox::button(int i) const {
    constexpr int width = ui::kNoticeTextWidth / 3;
    return {left() + i * width, top() + (kLines - 1) * pitch_, width, pitch_};
}

void LeaderBox::refresh() {
    for (const auto& entry : choice_.rows) {
        if (entry.leader.number >= 0) {
            state_.leaders.w8(entry.leader.number, kStatus, entry.marked ? 0 : 4);
        }
    }
    const sim::Economy economy(state_, rules_->economy);
    std::vector<ui::ChoiceOption> options;
    for (std::size_t i = 0; i < cards_.size(); ++i) {
        const auto& entry = choice_.rows[i];
        if (entry.leader.number < 0) {
            options.push_back({.text = cards_[i].title});
            continue;
        }
        const int upkeep = economy.officer_upkeep(who_, entry.leader.number);
        std::string text = std::format("{}\n{} {} {}", cards_[i].title, say("Upkeep", "Unterhalt"), upkeep, unit_);
        if (!cards_[i].skills.empty()) {
            text += "  -  " + cards_[i].skills;
        }
        options.push_back({.text = std::move(text)});
    }
    pages_ = ui::choice_pages(*fonts_, {}, options, kLines - kHeader - kFooter);
    reveal();
}

void LeaderBox::reveal() {
    for (std::size_t p = 0; p < pages_.size(); ++p) {
        if (std::ranges::find(pages_[p], static_cast<int>(focus_), &ui::ChoiceLine::option) != pages_[p].end()) {
            page_ = p;
            break;
        }
    }
    blocked_ = false;
}

void LeaderBox::turn(bool forward) {
    if (forward ? page_ + 1 < pages_.size() : page_ > 0) {
        page_ = forward ? page_ + 1 : page_ - 1;
        focus_ = static_cast<std::size_t>(pages_[page_].front().option);
        blocked_ = false;
    }
}

void LeaderBox::toggle() {
    if (choice_.toggle(focus_)) {
        refresh();
    } else {
        blocked_ = true;
    }
}

Expected<std::unique_ptr<ui::Screen>, std::string> choose_leaders(
    const Session& session, const save::SaveFile& game, const sim::Mission& mission, const campaign::Bag& bag,
    const campaign::Map& map, campaign::Level level, const campaign::ResearchLimits& limits, ui::BoxPlace place,
    std::function<ui::Transition(std::vector<int>)> accept,
    std::function<ui::Transition()> leave) {
    auto state = save::to_turn_state(game, "new game");
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    sim::reserve_map_leaders(*state, map.reserved_leaders);
    if (map.bring.ships) {
        auto progress = sim::start_mission(mission, {});
        sim::MissionStep step;
        campaign::limit_research(*state, *new_game_rules(session), mission, progress, limits, level, step);
    }
    auto choice = campaign::leader_choice(*state, *new_game_rules(session), mission, bag, map.bring, level);
    if (!choice) {
        return std::unique_ptr<ui::Screen>{};
    }
    auto economy = save::to_economy_state(game, "new game");
    if (!economy) {
        return Unexpected<std::string>{economy.error().message};
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    auto strings = session.assets->e_strings();
    if (!art || !fonts || !strings) {
        return Unexpected<std::string>{!art ? art.error() : !fonts ? fonts.error() : strings.error()};
    }
    ui::LeadersTexts texts;
    texts.e = *strings;
    texts.money_unit = ui::money_unit(session.assets->language());
    return std::unique_ptr<ui::Screen>{
        std::make_unique<LeaderBox>(session, *art, *fonts, texts, std::move(*choice), std::move(*economy),
                                    mission.human, place, std::move(accept), std::move(leave))};
}

}  // namespace openmoo2::app
