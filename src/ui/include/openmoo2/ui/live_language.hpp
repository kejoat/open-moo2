// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The language of an open window's own words (#1296): the one it was opened with, until the player chooses another one
// on the settings page over it (F10). Used like a plain Language.
#include "openmoo2/ui/access.hpp"

namespace openmoo2::ui {

class LiveLanguage {
public:
    LiveLanguage() noexcept = default;
    LiveLanguage(Language opened) noexcept  // NOLINT(google-explicit-constructor,hicpp-explicit-conversions)
        : opened_(opened) {}
    operator Language() const noexcept {  // NOLINT(google-explicit-constructor,hicpp-explicit-conversions)
        const Language now = access_language();
        return now == then_ ? opened_ : now;
    }

private:
    Language opened_ = Language::english;
    Language then_ = access_language();  // the program's when the window opened
};

}  // namespace openmoo2::ui
