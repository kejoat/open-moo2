// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The door in front of libvorbis (vorbis_reader.h). The library is compiled with DEBUG_MALLOC, its own name for "ask
// somebody else for memory": that is the counter below. When there is no more, or a function is called that only a
// writer needs, everything stops at once and jumps back here, because the library does not look at every answer.
#include "vorbis_reader.h"

#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#include "codec_internal.h"
#include "misc.h"
#include "psy.h"
#include "smallft.h"

#ifdef _MSC_VER
#define OPENMOO2_OF_THREAD __declspec(thread)
#else
#define OPENMOO2_OF_THREAD _Thread_local
#endif

// A piece of memory of a reader; what the library gets lies behind it.
typedef struct piece {
    struct piece* before;
    struct piece* after;
    size_t bytes;
    size_t fill;  // the head has 32 bytes, so that what follows lies as malloc would lay it
} piece;

struct openmoo2_vorbis {
    piece all;  // the first of a ring
    size_t memory, most;
    jmp_buf back;
    int answer;  // the first one that was not OK
    vorbis_info info;
    vorbis_comment notes;
    vorbis_dsp_state state;
    vorbis_block block;
    int64_t packets;
};

static OPENMOO2_OF_THREAD openmoo2_vorbis* at_work = NULL;

// Ends the work of the library and goes back to where it was called.
static void stop(int answer) {
    at_work->answer = answer;
    longjmp(at_work->back, 1);
}

// Memory for the library, always filled with zeros.
void* _VDBG_malloc(void* old, long bytes, char* file, long line) {
    const size_t size = bytes < 0 ? 0 : (size_t)bytes;
    const size_t all = sizeof(piece) + size;
    piece* p;
    (void)file;
    (void)line;
    if (at_work == NULL) {
        abort();  // a call past the door
    }
    if (bytes < 0 || all > OPENMOO2_VORBIS_MOST_MEMORY - at_work->memory) {
        stop(OPENMOO2_VORBIS_TOO_LARGE);
    }
    p = (piece*)calloc(1, all);
    if (p == NULL) {
        stop(OPENMOO2_VORBIS_TOO_LARGE);
        return NULL;
    }
    p->bytes = size;
    p->before = &at_work->all;
    p->after = at_work->all.after;
    p->after->before = p;
    at_work->all.after = p;
    at_work->memory += all;
    if (at_work->memory > at_work->most) {
        at_work->most = at_work->memory;
    }
    if (old != NULL) {
        const size_t had = ((piece*)old - 1)->bytes;
        memcpy(p + 1, old, had < size ? had : size);
        _VDBG_free(old, file, line);
    }
    return p + 1;
}

void _VDBG_free(void* old, char* file, long line) {
    piece* p;
    (void)file;
    (void)line;
    if (old == NULL) {
        return;
    }
    if (at_work == NULL) {
        abort();
    }
    p = (piece*)old - 1;
    p->before->after = p->after;
    p->after->before = p->before;
    at_work->memory -= sizeof(piece) + p->bytes;
    free(p);
}

openmoo2_vorbis* openmoo2_vorbis_new(void) {
    openmoo2_vorbis* r = (openmoo2_vorbis*)calloc(1, sizeof(openmoo2_vorbis));
    if (r != NULL) {
        r->all.before = r->all.after = &r->all;
        r->answer = OPENMOO2_VORBIS_DAMAGED;  // until it has begun
    }
    return r;
}

// All memory at once: the library's own way of clearing up is not needed, and not trusted after a stop.
void openmoo2_vorbis_delete(openmoo2_vorbis* r) {
    piece* p;
    if (r == NULL) {
        return;
    }
    for (p = r->all.after; p != &r->all;) {
        piece* const next = p->after;
        free(p);
        p = next;
    }
    free(r);
}

// What vorbis_synthesis_init() would build for this header, in bytes; stops adding beyond the limit.
static int64_t tables_of(const codec_setup_info* c) {
    int64_t sum = 0;
    int i;
    for (i = 0; i < c->books && sum <= OPENMOO2_VORBIS_MOST_TABLES; ++i) {
        const dec_codebook* b = c->decbooks + i;
        int64_t each = b->maptype != 0 ? (int64_t)sizeof(float) * b->dim : 0;
        int64_t used = b->entries;
        if (b->codelengths != NULL) {  // with a list of its words
            int32_t n;
            used = 0;
            for (n = 0; n < b->entries; ++n) {
                used += b->codelengths[n] > 0;
            }
            each += (int64_t)(sizeof(ogg_int64_t) + sizeof(ogg_uint32_t) + sizeof(ogg_int32_t) + 1);
        }
        sum += used * each;
    }
    for (i = 0; i < c->residues && sum <= OPENMOO2_VORBIS_MOST_TABLES; ++i) {
        const vorbis_info_residue0* v = (const vorbis_info_residue0*)c->residue_param[i];
        const int64_t row =
            (int64_t)(sizeof(int*) + sizeof(piece)) + (int64_t)sizeof(int) * c->decbooks[v->groupbook].dim;
        sum += v->partvals * row;
    }
    return sum;
}

static int curves_fit(const codec_setup_info* c) {
    int i;
    for (i = 0; i < c->floors; ++i) {
        if (c->floor_type[i] == 0) {
            const vorbis_info_floor0* f = (const vorbis_info_floor0*)c->floor_param[i];
            if (f->order > OPENMOO2_VORBIS_MOST_ORDER || f->barkmap > OPENMOO2_VORBIS_MOST_POINTS) {
                return 0;
            }
        }
    }
    return 1;
}

int openmoo2_vorbis_begin(openmoo2_vorbis* r, const unsigned char* form, size_t form_bytes, const unsigned char* setup,
                          size_t setup_bytes) {
    // Notes without a word in them, as the library wants to see some.
    static const unsigned char kNoNotes[] = {3, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, 0, 0, 0, 0, 1};
    const unsigned char* const data[3] = {form, kNoNotes, setup};
    const size_t bytes[3] = {form_bytes, sizeof(kNoNotes), setup_bytes};
    openmoo2_vorbis* const outer = at_work;
    at_work = r;
    if (setjmp(r->back) == 0) {
        volatile int i;
        r->answer = OPENMOO2_VORBIS_OK;
        vorbis_info_init(&r->info);
        vorbis_comment_init(&r->notes);
        for (i = 0; i < 3; ++i) {
            ogg_packet p;
            memset(&p, 0, sizeof(p));
            p.packet = (unsigned char*)data[i];
            p.bytes = (long)bytes[i];
            p.b_o_s = i == 0;
            p.packetno = i;
            if (vorbis_synthesis_headerin(&r->info, &r->notes, &p) != 0) {
                stop(OPENMOO2_VORBIS_DAMAGED);
            }
        }
        if (!curves_fit((const codec_setup_info*)r->info.codec_setup) ||
            tables_of((const codec_setup_info*)r->info.codec_setup) > OPENMOO2_VORBIS_MOST_TABLES) {
            stop(OPENMOO2_VORBIS_TOO_LARGE);
        }
        if (vorbis_synthesis_init(&r->state, &r->info) != 0 || vorbis_block_init(&r->state, &r->block) != 0) {
            stop(OPENMOO2_VORBIS_DAMAGED);
        }
        r->packets = 3;
    }
    at_work = outer;
    return r->answer;
}

int openmoo2_vorbis_packet(openmoo2_vorbis* r, const unsigned char* packet, size_t bytes, int64_t position, int last) {
    openmoo2_vorbis* const outer = at_work;
    if (r->answer != OPENMOO2_VORBIS_OK) {
        return r->answer;
    }
    at_work = r;
    if (setjmp(r->back) == 0) {
        ogg_packet p;
        memset(&p, 0, sizeof(p));
        p.packet = (unsigned char*)packet;
        p.bytes = (long)bytes;
        p.e_o_s = last;
        p.granulepos = position;
        p.packetno = r->packets++;
        // What the packet before gave has been seen.
        vorbis_synthesis_read(&r->state, vorbis_synthesis_pcmout(&r->state, NULL));
        if (vorbis_synthesis(&r->block, &p) != 0 || vorbis_synthesis_blockin(&r->state, &r->block) != 0) {
            stop(OPENMOO2_VORBIS_DAMAGED);
        }
    }
    at_work = outer;
    return r->answer;
}

size_t openmoo2_vorbis_samples(openmoo2_vorbis* r, const float* const** channels) {
    float** out = NULL;
    int n;
    if (r->answer != OPENMOO2_VORBIS_OK) {
        return 0;
    }
    n = vorbis_synthesis_pcmout(&r->state, &out);
    *channels = (const float* const*)out;
    return n > 0 ? (size_t)n : 0;
}

size_t openmoo2_vorbis_memory(const openmoo2_vorbis* r, size_t* most) {
    if (most != NULL) {
        *most = r->most;
    }
    return r->memory;
}

// The writer is not in the program. Its functions stand in tables and branches the reader never takes; these three are
// called for things that are not there.
void drft_clear(drft_lookup* l) {
    (void)l;
}
void vorbis_bitrate_clear(bitrate_manager_state* b) {
    (void)b;
}
void _vi_psy_free(vorbis_info_psy* i) {
    (void)i;
}

// The others are never reached; if one is, the file counts as damaged.
static void never(void) {
    if (at_work == NULL) {
        abort();
    }
    stop(OPENMOO2_VORBIS_DAMAGED);
}
void drft_init(drft_lookup* l, int n) {
    (void)l;
    (void)n;
    never();
}
void drft_forward(drft_lookup* l, float* data) {
    (void)l;
    (void)data;
    never();
}
void _ve_envelope_init(envelope_lookup* e, vorbis_info* vi) {
    (void)e;
    (void)vi;
    never();
}
void _ve_envelope_clear(envelope_lookup* e) {
    (void)e;
    never();
}
long _ve_envelope_search(vorbis_dsp_state* v) {
    (void)v;
    never();
    return 0;
}
void _ve_envelope_shift(envelope_lookup* e, long shift) {
    (void)e;
    (void)shift;
    never();
}
int _ve_envelope_mark(vorbis_dsp_state* v) {
    (void)v;
    never();
    return 0;
}
void vorbis_bitrate_init(vorbis_info* vi, bitrate_manager_state* b) {
    (void)vi;
    (void)b;
    never();
}
int vorbis_bitrate_managed(vorbis_block* vb) {
    (void)vb;
    never();
    return 0;
}
float vorbis_lpc_from_data(float* data, float* lpc, int n, int m) {
    (void)data;
    (void)lpc;
    (void)n;
    (void)m;
    never();
    return 0;
}
void vorbis_lpc_predict(float* coeff, float* prime, int m, float* data, long n) {
    (void)coeff;
    (void)prime;
    (void)m;
    (void)data;
    (void)n;
    never();
}
vorbis_look_psy_global* _vp_global_look(vorbis_info* vi) {
    (void)vi;
    never();
    return NULL;
}
void _vp_global_free(vorbis_look_psy_global* look) {
    (void)look;
    never();
}
void _vp_psy_init(vorbis_look_psy* p, vorbis_info_psy* vi, vorbis_info_psy_global* gi, int n, long rate) {
    (void)p;
    (void)vi;
    (void)gi;
    (void)n;
    (void)rate;
    never();
}
void _vp_psy_clear(vorbis_look_psy* p) {
    (void)p;
    never();
}
float _vp_ampmax_decay(float amp, vorbis_dsp_state* vd) {
    (void)amp;
    (void)vd;
    never();
    return 0;
}
void _vp_noisemask(vorbis_look_psy* p, float* logmdct, float* logmask) {
    (void)p;
    (void)logmdct;
    (void)logmask;
    never();
}
void _vp_tonemask(vorbis_look_psy* p, float* logfft, float* logmask, float global_specmax, float local_specmax) {
    (void)p;
    (void)logfft;
    (void)logmask;
    (void)global_specmax;
    (void)local_specmax;
    never();
}
void _vp_offset_and_mix(vorbis_look_psy* p, float* noise, float* tone, int offset_select, float* logmask, float* mdct,
                        float* logmdct) {
    (void)p;
    (void)noise;
    (void)tone;
    (void)offset_select;
    (void)logmask;
    (void)mdct;
    (void)logmdct;
    never();
}
void _vp_couple_quantize_normalize(int blobno, vorbis_info_psy_global* g, vorbis_look_psy* p, vorbis_info_mapping0* vi,
                                   float** mdct, int** iwork, int* nonzero, int sliding_lowpass, int ch) {
    (void)blobno;
    (void)g;
    (void)p;
    (void)vi;
    (void)mdct;
    (void)iwork;
    (void)nonzero;
    (void)sliding_lowpass;
    (void)ch;
    never();
}
