// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/data_names.hpp"

#include "openmoo2/app/comforts.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::app {

// A name of the player's data (font codes) as UTF-8.
std::string data_name(const Session& session, std::string_view codes) {
    return render::font_text_to_utf8(codes, session.assets && session.assets->language() == 1);
}

}  // namespace openmoo2::app
