// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFLAC can open files by their name; ours only ever gets bytes (flac_sound.cpp). On Windows it calls helpers of its
// own for that and for messages of debug builds: these here open nothing and say nothing.
#ifdef _WIN32
#include "share/win_utf8_io.h"

FILE* fopen_utf8(const char* filename, const char* mode) {
    (void)filename;
    (void)mode;
    return NULL;
}

int fprintf_utf8(FILE* stream, const char* format, ...) {
    (void)stream;
    (void)format;
    return 0;
}
#else
typedef int openmoo2_flac_no_files;  // a C file must not be empty
#endif
