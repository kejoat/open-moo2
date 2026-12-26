// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Compiles the parts of Wuffs named in wuffs_parts.hpp. No code of our own here; warnings about it are switched off.
#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4701 4702 4703)  // these come late, from the optimiser
#endif
#define WUFFS_IMPLEMENTATION
#include "wuffs_parts.hpp"
#ifdef _MSC_VER
#pragma warning(pop)
#endif
