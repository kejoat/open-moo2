// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The parts of Wuffs we use (#1177): the readers of five picture formats and the conversion of their colours. The same
// choice for the file that compiles it (wuffs_library.cpp) and the one that calls it (picture_file.cpp).
#define WUFFS_CONFIG__MODULES
#define WUFFS_CONFIG__MODULE__BASE__CORE
#define WUFFS_CONFIG__MODULE__BASE__INTERFACES
#define WUFFS_CONFIG__MODULE__BASE__PIXCONV
#define WUFFS_CONFIG__MODULE__BMP
#define WUFFS_CONFIG__MODULE__GIF
#define WUFFS_CONFIG__MODULE__JPEG
#define WUFFS_CONFIG__MODULE__TARGA
#define WUFFS_CONFIG__MODULE__VP8  // the lossy half of WebP
#define WUFFS_CONFIG__MODULE__WEBP
// The colours are only ever wanted in this order.
#define WUFFS_CONFIG__DST_PIXEL_FORMAT__ENABLE_ALLOWLIST
#define WUFFS_CONFIG__DST_PIXEL_FORMAT__ALLOW_BGRA_NONPREMUL
// The plain code on every processor: what the fuzzer tests on Linux is what runs on Windows.
#define WUFFS_CONFIG__AVOID_CPU_ARCH

#include <wuffs/wuffs-v0.4.c>
