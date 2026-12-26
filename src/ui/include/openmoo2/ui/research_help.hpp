// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The help box of a technology in the research dialog (docs/re/research-screen.md "The help of a technology"): a right
// click on a line of a slot or of the field list opens it. The box with a title (ui/titled_box.hpp) with the text of
// the technology's help record, its lines widened to one width, and the cost of the whole project in the middle below
// it.
#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::ui {

// Box, texts and words of the technology help.
struct ResearchHelpArt {
    std::shared_ptr<const NoticeBoxArt> box{};
    std::shared_ptr<const render::FontSet> fonts{};
    std::map<std::uint16_t, Assets::HelpRecord> texts{};  // by technology
    std::string cost{};                                   // the words before the number
    std::string unit{};                                   // after it
};
// Without the texts: the caller adds those of the technologies it shows with add_research_help.
[[nodiscard]] Expected<std::shared_ptr<ResearchHelpArt>, std::string> load_research_help(Assets& assets);
void add_research_help(Assets& assets, ResearchHelpArt& art, std::uint16_t app);

void draw_research_help(Surface& surface, const ResearchHelpArt& art, const Assets::HelpRecord& record,
                        std::int32_t cost, BoxPlace place);

// Any click or key closes it; with the original's keys only Escape does, and Enter as a click.
class ResearchHelpBox final : public Screen {
public:
    ResearchHelpBox(std::shared_ptr<const ResearchHelpArt> art, std::uint16_t app, std::int32_t cost, BoxPlace place)
        : art_(std::move(art)), app_(app), cost_(cost), place_(place) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "research-help"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // A click counts where and when the button is let go, as in the original.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return {held_everywhere()}; }
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override { return one_field_key(key); }
    void draw(Surface& surface) override;
    [[nodiscard]] std::uint16_t app() const noexcept { return app_; }
    [[nodiscard]] std::int32_t cost() const noexcept { return cost_; }

private:
    std::shared_ptr<const ResearchHelpArt> art_;
    std::uint16_t app_;
    std::int32_t cost_;
    BoxPlace place_;
};

}  // namespace openmoo2::ui
