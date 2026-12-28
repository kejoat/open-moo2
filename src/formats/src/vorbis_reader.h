// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The reader of the makers of OGG (libvorbis) behind a small door of our own (#2123). It gets one packet after the
// other and gives samples. Two things the library itself does not do for files of strangers happen here: every byte of
// memory it asks for is counted and has a limit, and what a header wants to be built is added up before anything is
// built.
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct openmoo2_vorbis openmoo2_vorbis;

enum openmoo2_vorbis_answer {
    OPENMOO2_VORBIS_OK = 0,
    OPENMOO2_VORBIS_DAMAGED = -1,    // the packet is none, or does not fit the others
    OPENMOO2_VORBIS_TOO_LARGE = -2,  // its tables or its memory go beyond the limit
};

// The tables a header may ask for, and all memory of one reader, both in bytes. The files of the makers' own writer
// need at most 0.2 MB in all (36 of them, every usual rate and quality).
#define OPENMOO2_VORBIS_MOST_TABLES (1024 * 1024)
#define OPENMOO2_VORBIS_MOST_MEMORY (4 * 1024 * 1024)
// The older kind of curve (floor 0), which the makers' writer of today cannot write any more, is worked out anew for
// every packet: so many steps and points it may have at most, so that a packet costs little.
#define OPENMOO2_VORBIS_MOST_ORDER 64
#define OPENMOO2_VORBIS_MOST_POINTS 1024

// Null = no memory.
openmoo2_vorbis* openmoo2_vorbis_new(void);
void openmoo2_vorbis_delete(openmoo2_vorbis* reader);

// The first and the third packet of the file; the second one holds only notes and never comes here. After that the
// reader is ready. Any answer but OK is final.
int openmoo2_vorbis_begin(openmoo2_vorbis* reader, const unsigned char* form, size_t form_bytes,
                          const unsigned char* setup, size_t setup_bytes);

// A packet of sound. `position` = that of its page when it is the last one that ends there, else -1.
int openmoo2_vorbis_packet(openmoo2_vorbis* reader, const unsigned char* packet, size_t bytes, int64_t position,
                           int last);
// The samples it gave, one channel after the other in `channels`; how many each has. They count until the next packet.
size_t openmoo2_vorbis_samples(openmoo2_vorbis* reader, const float* const** channels);

// The memory of this reader now, and the most it ever was.
size_t openmoo2_vorbis_memory(const openmoo2_vorbis* reader, size_t* most);

#ifdef __cplusplus
}
#endif
