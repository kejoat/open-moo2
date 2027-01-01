// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The panels of mods beside the screens of a running game (#2846, docs/design/scripting.md section 13; Remake only):
// which of them the player has switched on, and what stands in them. They are filled from the same facts as the page of
// a mod (window_facts), again only when the game, its scripts, the language or the colony on the screen are others, and
// only while they can be seen. Nothing here changes the game or a save.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/mods/mod.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/ui/mod_panels.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

// Whether the player has switched on the panel of this mod beside a screen (place in mods::kPanelScreens). Each is off
// until he does; his choice holds for every game and for other versions of the mod, which ask for his yes themselves.
[[nodiscard]] bool panel_switched_on(const Session& session, const mods::Mod& mod, std::size_t screen);
void switch_panel(Session& session, const mods::Mod& mod, std::size_t screen, bool on);
// Whether a running script of this game has any panel, switched on or not.
[[nodiscard]] bool game_has_panels(const Session& session);

// Joins the panels (ui::ModPanels) with the game and the open screens.
class PanelsBeside {
public:
    PanelsBeside(Session& session, ui::ScreenStack& stack) : session_(session), stack_(stack) {
        panels_.on_press([this](std::size_t page, std::size_t part) { press(page, part); });
        session_.window_comes = [this] { return window_comes(); };
    }
    ~PanelsBeside() { session_.window_comes = nullptr; }
    PanelsBeside(const PanelsBeside&) = delete;
    PanelsBeside& operator=(const PanelsBeside&) = delete;

    // Before every event and every picture: which screen is there, whether something lies over it. `stage`: the whole
    // picture of the window, `factor`: its dots per dot of a box. Costs nothing in a game without a mod's script.
    void look(render::Size stage, std::int32_t factor);
    // Before a picture is drawn: fills what is seen and is not filled yet.
    void fill();
    // The key of the panels; false = this screen has none and no mod of the game has one, so the key stays free.
    bool next();
    bool key(const ui::InputEvent& event) { return !stack_.fading() && panels_.key(event); }
    // At every tick: the map is open at the start of his turn, so the mods act that may do so by themselves (#2847),
    // one after the other, and each has its note.
    void act();
    bool mouse(const ui::InputEvent& event, render::Point stage, render::Point picture) {
        if (stack_.fading()) {  // nothing is clicked now, but a button that is let go is let go
            if (event.type == ui::InputEvent::Type::mouse_up) {
                panels_.press_lost();
            }
            return false;
        }
        if (on_sign(picture) && event.type == ui::InputEvent::Type::mouse_down) {
            if (event.button == ui::MouseButton::left) {
                press_sign();
            }
            return true;
        }
        return panels_.mouse(event, stage, picture) ||
               (on_sign(picture) && event.type != ui::InputEvent::Type::mouse_up);
    }
    [[nodiscard]] bool covers(render::Point stage, render::Point picture) const noexcept {
        return !stack_.fading() && (panels_.covers(stage, picture) || on_sign(picture));
    }
    // The words at the pointer, where covers() is true.
    [[nodiscard]] std::string tooltip(render::Point stage, render::Point picture) const;
    void draw_over_picture(ui::Surface& picture);
    [[nodiscard]] std::optional<ui::ClickSound> sound(const ui::InputEvent& event, render::Point stage,
                                                      render::Point picture) const noexcept {
        if (!stack_.fading() && on_sign(picture) && event.type == ui::InputEvent::Type::mouse_down) {
            return ui::ClickSound::field;
        }
        return stack_.fading() ? std::nullopt : panels_.sound(event, stage, picture);
    }
    // The screen that has a panel switched on, from 1; 0 = none.
    [[nodiscard]] std::size_t beside() const;
    // The same with whether they are open: another number = the screen gets another size. 0 = none.
    [[nodiscard]] std::size_t shape() const {
        const std::size_t screen = beside();
        return screen == 0 ? 0 : screen * 2 + (panels_.open() ? std::size_t{1} : std::size_t{0});
    }

    [[nodiscard]] ui::ModPanels& panels() noexcept { return panels_; }
    [[nodiscard]] const ui::ModPanels& panels() const noexcept { return panels_; }
    // How often a script has filled a panel, and the instructions of the last round of fillings, for the tests.
    [[nodiscard]] std::uint32_t runs() const noexcept { return runs_; }
    [[nodiscard]] std::uint64_t work() const noexcept { return work_; }

private:
    // What the panels were filled for.
    struct For {
        const void* game = nullptr;
        const void* scripts = nullptr;
        std::uint16_t viewer = 0;
        Language language = Language::english;
        std::size_t screen = 0;
        std::optional<std::uint16_t> colony{};
        std::string switched{}, allowed{};
        std::vector<Scout> scouts{};  // who explores by himself is in no fleet of the lists
        friend bool operator==(const For&, const For&) = default;
    };
    [[nodiscard]] std::optional<std::uint16_t> colony_on_screen() const;
    // The map below everything has the next window of the turn ready.
    [[nodiscard]] bool window_comes() const;
    // A press of a button of a panel: the page it stands on and its part.
    void press(std::size_t page, std::size_t part);
    // The sign on the left frame of the map: a mod may act by itself.
    [[nodiscard]] bool on_sign(render::Point picture) const noexcept;
    void press_sign();
    bool sign_ = false;       // it is seen
    bool sign_free_ = false;  // and nothing lies over the map
    std::shared_ptr<const ui::MetalArt> art_{};
    std::int32_t factor_ = 1;
    render::Size picture_{ui::kScreenSize};
    struct Buttons {
        std::size_t script = 0;
        std::vector<mods::WindowPart> parts{};
    };
    std::vector<Buttons> buttons_{};  // what the pages that are seen were made of, in their order
    [[nodiscard]] std::vector<ui::ModPage> filled(std::size_t screen, std::optional<std::uint16_t> colony);

    Session& session_;
    ui::ScreenStack& stack_;
    ui::ModPanels panels_{};
    const ui::Assets* art_of_ = nullptr;
    std::optional<For> filled_for_{};
    // Keep what `filled_for_` names alive, so that no other game comes to lie at the same address.
    std::shared_ptr<const save::SaveFile> game_{};
    std::shared_ptr<const std::vector<mods::GameScript>> scripts_{};
    std::uint64_t number_ = 0;
    std::uint32_t runs_ = 0;
    std::uint64_t work_ = 0;
};

}  // namespace openmoo2::app
