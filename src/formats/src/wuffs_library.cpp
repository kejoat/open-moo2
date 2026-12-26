// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Compiles the parts of Wuffs named in wuffs_parts.hpp. No code of our own here; warnings about it are switched off.
#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4701 4702 4703)  // these come late, from the optimiser
// Never optimised by MSVC: with /O2 (seen 2026-12-26) it loses a check for the end of the data in the reader of packed
// BMP files, which then reads behind a cut file. tests/formats/picture_file_test.cpp looks for this in every format.
#pragma optimize("", off)
#endif
#define WUFFS_IMPLEMENTATION
#include "wuffs_parts.hpp"
#ifdef _MSC_VER
#pragma optimize("", on)
#pragma warning(pop)
#endif
