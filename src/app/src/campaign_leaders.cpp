// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders in the bag, in the same box as a choice in the story (campaign_leaders.hpp).
#include "campaign_leaders.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "campaign_boxes.hpp"
#include "game_inputs.hpp"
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
constexpr int kLines = static_cast<int>(ui::kTitledBoxLines), kFooter = 2;
constexpr int kLeft = 20, kTop = 42, kIndent = 20;  // as in ChoiceBoxScreen
constexpr int kMark = 9;                            // the frame of a check mark, in pixels

// The brightest colour of the letters, for the check marks.
std::uint8_t brightest(const ui::Surface& surface, const ui::LetterRamp& ramp) {
    return *std::ranges::max_element(ramp, {}, [&](std::uint8_t index) {
        const auto& c = surface.palette()[index];
        return int{c.r} + c.g + c.b;
    });
}

// A check mark: a frame, filled when it is marked. What cannot come has a line instead.
void draw_mark(ui::Surface& surface, render::Point at, std::uint8_t colour, bool marked, bool available) {
    constexpr int kInner = 2;
    for (int y = 0; y < kMark; ++y) {
        for (int x = 0; x < kMark; ++x) {
            const bool frame = x == 0 || y == 0 || x == kMark - 1 || y == kMark - 1;
            const bool inside = x >= kInner && y >= kInner && x < kMark - kInner && y < kMark - kInner;
            if (available ? frame || (marked && inside) : y == kMark / 2 && x >= kInner && x < kMark - kInner) {
                surface.pixels().put({at.x + x, at.y + y}, colour);
            }
        }
    }
}

// The list on pages of at most `lines`; "Back" and "Next" stand in the box's own last line, so choice_pages() need not
// keep two for them.
std::vector<ui::ChoicePage> list_pages(const render::FontSet& fonts, const std::vector<ui::ChoiceOption>& options,
                                       std::size_t lines) {
    constexpr std::size_t kKept = 2;
    auto pages = ui::choice_pages(fonts, {}, options, lines);
    if (pages.size() > 1) {
        if (auto fuller = ui::choice_pages(fonts, {}, options, lines + kKept); fuller.size() > 1) {
            return fuller;
        }
    }
    return pages;
}

}  // namespace

LeaderBox::LeaderBox(const Session& session, std::shared_ptr<const ui::NoticeBoxArt> art,
                     std::shared_ptr<const render::FontSet> fonts, const ui::LeadersTexts& texts,
                     campaign::LeaderChoice choice, sim::EconomyState state, int who, ui::BoxPlace place,
                     std::function<ui::Transition(std::vector<int>)> accept, std::function<ui::Transition()> leave,
                     const std::vector<std::string>& hulls, const campaign::TakenBehind& later)
    : session_(session),
      later_(later),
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
    place_ = place;
    // Give the preview the same experience, employer and skills as an arrival.
    for (const auto& entry : choice_.rows) {
        const auto& l = entry.leader;
        std::string ship;
        if (entry.ship >= 0) {
            const auto& s = choice_.ships.at(static_cast<std::size_t>(entry.ship));
            // The three support ships are named after what they are; a warship says its class.
            const auto hull = static_cast<std::size_t>(s.design.hull);
            const auto kind = s.kind != 0           ? std::string{}
                              : hull < hulls.size() ? "  -  " + hulls[hull]
                                                    : std::format("  -  {} {}", say("Hull", "Größe"), hull);
            ship = std::format("{}. {}{}  -  {} XP", entry.ship + 1, s.design.name, kind, s.experience);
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
        const auto kind =
            entry.kind == 0 ? say("Ship officer", "Schiffsoffizier") : say("Colony leader", "Kolonieführer");
        cards_.push_back(
            {ship + std::format("{}  -  {}  -  {} {}", row.name, kind, say("Level", "Stufe"), row.level + 1),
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
        } else if (e.key == Key::left || e.key == Key::right || e.key == Key::page_up || e.key == Key::page_down) {
            turn(e.key == Key::right || e.key == Key::page_down);
        }
    } else if (e.type == Type::mouse_wheel && e.wheel != 0) {
        turn(e.wheel < 0);
    } else if (e.type != Type::mouse_wheel) {
        pointer_ = e.pos;
        // One line is lit, for the pointer and for the keys.
        for (std::size_t i = 0; i < cards_.size(); ++i) {
            if (const auto field = row_field(i); i != focus_ && field && field->contains(e.pos)) {
                focus_ = i;
                blocked_ = false;
                break;
            }
        }
        if (e.type == Type::mouse_down && e.button == ui::MouseButton::left && rest_ == 0) {
            return click(e.pos);
        }
    }
    return ui::Transition::stay();
}

ui::Transition LeaderBox::tick() {
    rest_ = std::max(rest_ - 1, 0);
    return ui::Transition::stay();
}

std::string LeaderBox::about_others() const {
    const auto takes = [this](const sim::FleetShip& s) { return later_.takes(s); };
    // An officer waits with his ship, or goes on alone when no map takes ships any more.
    const auto leader_waits = [&](const campaign::LeaderChoice::Row& row) {
        const auto ship = static_cast<std::size_t>(row.ship);
        return row.ship < 0 || ship >= choice_.ships.size() ? later_.takes_leader(row.leader.number)
                                                            : later_.takes_officer(choice_.ships[ship]);
    };
    std::size_t leaders = 0, leaders_wait = 0, ships = 0, ships_wait = 0;
    for (const auto& row : choice_.rows) {
        if (row.marked) {
            continue;  // this one comes along
        }
        if (const auto ship = static_cast<std::size_t>(row.ship); row.ship >= 0 && ship < choice_.ships.size()) {
            ++ships;
            ships_wait += takes(choice_.ships[ship]) ? std::size_t{1} : std::size_t{0};
        }
        if (row.leader.number >= 0) {
            ++leaders;
            leaders_wait += leader_waits(row) ? std::size_t{1} : std::size_t{0};
        }
    }
    if (leaders + ships == 0) {
        return {};
    }
    if (leaders_wait + ships_wait == 0) {
        return say("The others stay behind for good.", "Die übrigen bleiben für immer zurück.");
    }
    if (leaders_wait == leaders && ships_wait == ships) {
        return say("The others wait for a later map.", "Die übrigen warten auf eine spätere Karte.");
    }
    if ((leaders_wait > 0 && leaders_wait < leaders) || (ships_wait > 0 && ships_wait < ships)) {
        return say("Not all of the others can wait.", "Nicht alle übrigen können warten.");
    }
    return leaders_wait > 0 ? say("Only leaders wait for a later map.", "Nur Anführer warten auf eine spätere Karte.")
                            : say("Only ships wait for a later map.", "Nur Schiffe warten auf eine spätere Karte.");
}

ui::Transition LeaderBox::click(render::Point at) {
    const auto hit = [&](const std::optional<render::Rect>& field) { return field && field->contains(at); };
    if (hit(close_field())) {
        return leave_();
    }
    if (hit(button(1))) {
        return accept_(choice_.marked());
    }
    if (hit(button(0)) || hit(button(2))) {
        turn(hit(button(2)));
        return ui::Transition::stay();
    }
    for (std::size_t i = 0; i < cards_.size(); ++i) {
        if (hit(row_field(i))) {
            focus_ = i;
            toggle();
            break;
        }
    }
    return ui::Transition::stay();
}

std::vector<ui::HeldButton> LeaderBox::held_buttons() const {
    std::vector<ui::HeldButton> out;
    const auto add = [&out](const std::optional<render::Rect>& field) {
        if (field) {
            out.push_back({.field = *field});
        }
    };
    for (std::size_t i = 0; i < cards_.size(); ++i) {
        add(row_field(i));
    }
    for (const int i : {0, 1, 2}) {
        add(button(i));
    }
    add(close_field());
    return out;
}

void LeaderBox::draw(ui::Surface& surface) {
    if (!art_) {
        return;
    }
    ui::draw_notice_frame_at(surface, *art_, box_);
    render::TextStyle style;
    style.font = ui::kNoticeFont;
    style.outline_style = 0;
    const ui::LetterRamp plain = ui::notice_text_ramp(*art_, surface, ui::kNoticeTextBaseMap);
    const ui::LetterRamp bright = ui::shaded(surface, plain, ui::kBrightLetters),
                         dim = ui::shaded(surface, plain, ui::kDimLetters);
    const auto pointed = [&](const std::optional<render::Rect>& field) {
        return field && pointer_ && field->contains(*pointer_);
    };
    style.colours = plain;
    const bool fleet = !choice_.ships.empty();
    ui::draw_box_title(surface, *fonts_, style.colours, box_.at,
                       fleet ? say("What comes along?", "Was kommt mit?") : say("Who comes along?", "Wer kommt mit?"));
    const auto print = [&](int x, int y, std::string_view text) {
        render::draw_text(surface.pixels(), *fonts_, style, {x, y}, text, nullptr);
    };
    // How many are marked and how many may come.
    const auto used = choice_.counts();
    const int most = std::min(choice_.limit, choice_.places[0] + choice_.places[1]);
    int head = top();
    if (fleet) {
        print(left(), head, std::format("{} {}/{}", say("Ships", "Schiffe"), choice_.ship_count(), choice_.ship_limit));
        head += pitch_;
    }
    print(left(), head,
          std::format("{} {}/{} ({} {}/{}, {} {}/{})", say("Leaders", "Anführer"), used[0] + used[1], most,
                      say("officers", "Offiziere"), used[0], choice_.places[0], say("colony", "Kolonie"), used[1],
                      choice_.places[1]));
    head += pitch_;
    if (pages_.size() > 1) {
        const auto page = std::format("{} {}/{}", say("Page", "Seite"), page_ + 1, pages_.size());
        print(left() + ui::kNoticeTextWidth - render::text_width(*fonts_, style, page), top(), page);
    }
    std::string hint = about_others();
    if (blocked_) {
        const auto& row = choice_.rows[focus_];
        hint = row.available && (row.leader.number < 0 || choice_.places[row.kind] > 0)
                   ? say("No place left: unmark another one first.", "Kein Platz mehr: wähle zuerst etwas ab.")
                   : say("Cannot come to this map.", "Kann auf diese Karte nicht mitkommen.");
        style.colours = bright;
    }
    print(left(), head, hint);
    int y = top() + header() * pitch_;
    for (const auto& line : pages_[page_]) {
        if (line.option >= 0) {
            const auto i = static_cast<std::size_t>(line.option);
            const auto& entry = choice_.rows[i];
            style.colours = !entry.available ? dim : i == focus_ ? bright : plain;
            if (line.first) {
                draw_mark(surface, {left(), y + (pitch_ - kMark) / 2 - 1}, brightest(surface, style.colours),
                          entry.marked, entry.available);
            }
            print(left() + kIndent, y, line.text);
        }
        y += pitch_;
    }
    const auto label = [&](int index, const std::string& text) {
        if (const auto field = button(index)) {
            style.colours = pointed(field) ? bright : plain;
            print(field->x + (field->w - render::text_width(*fonts_, style, text)) / 2, field->y, text);
        }
    };
    label(0, say("Back", "Zurück"));
    label(1, "Start");
    label(2, say("Next", "Weiter"));
}

std::string LeaderBox::say(std::string_view en, std::string_view de) const {
    return render::utf8_to_font_text(campaign_words(session_, en, de));
}

int LeaderBox::left() const {
    return box_.at.x + kLeft;
}
int LeaderBox::top() const {
    return box_.at.y + kTop;
}

std::optional<render::Rect> LeaderBox::button(int i) const {
    if ((i == 0 && page_ == 0) || (i == 2 && page_ + 1 >= pages_.size())) {
        return std::nullopt;
    }
    constexpr int width = ui::kNoticeTextWidth / 3;
    return render::Rect{left() + i * width, top() + (lines_ - 1) * pitch_, width, pitch_};
}

std::optional<render::Rect> LeaderBox::close_field() const {
    const auto close = art_ ? art_->close[0] : nullptr;
    return close ? std::optional{render::Rect{box_.close_at.x, box_.close_at.y, close->size.w, close->size.h}}
                 : std::nullopt;
}

std::optional<render::Rect> LeaderBox::row_field(std::size_t row) const {
    const auto& page = pages_[page_];
    const auto is = [row](const ui::ChoiceLine& line) { return line.option == static_cast<int>(row); };
    const auto first = std::ranges::find_if(page, is);
    if (first == page.end()) {
        return std::nullopt;
    }
    const auto count = static_cast<int>(std::ranges::count_if(page, is));
    return render::Rect{left(), top() + (header() + static_cast<int>(first - page.begin())) * pitch_,
                        ui::kNoticeTextWidth, count * pitch_};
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
    pages_ = list_pages(*fonts_, options, static_cast<std::size_t>(kLines - header() - kFooter));
    // The box never shrinks under the pointer when a line gets shorter.
    for (const auto& page : pages_) {
        lines_ = std::max(lines_, header() + static_cast<int>(page.size()) + kFooter);
    }
    box_ = ui::titled_box_layout(lines_ * pitch_ - 1, place_);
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
    const campaign::Map& map, campaign::Level level, const campaign::ResearchLimits& limits,
    const campaign::TakenBehind& later, ui::BoxPlace place, std::function<ui::Transition(std::vector<int>)> accept,
    std::function<ui::Transition()> leave) {
    auto state = save::to_turn_state(game, "new game");
    if (!state) {
        return Unexpected<std::string>{state.error().message};
    }
    if (const std::string error = fill_ship_texts(session, *state); !error.empty()) {
        return Unexpected<std::string>{error};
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
    // The names that every window shows, a mod's too; those of the game in `state` go into saves.
    std::vector<std::string> hulls = state->hull_names;
    if (const auto shown = session.assets->shown_tech_names()) {
        constexpr std::size_t kHullNames = 542;
        for (std::size_t k = 0; k < hulls.size() && kHullNames + k < (*shown)->size(); ++k) {
            hulls[k] = (**shown)[kHullNames + k];
        }
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<LeaderBox>(session, *art, *fonts, texts, std::move(*choice),
                                                                   std::move(*economy), mission.human, place,
                                                                   std::move(accept), std::move(leave), hulls, later)};
}

}  // namespace openmoo2::app
