/*
 * The PS2 display list, read on the 3DS. Written for speed on the ARM11, after the formats documented by the PC port
 * (port/src/gs/gs_core.c, gs_vu1.c):
 *   - a frame is one DMA chain on VIF1; its blocks are used where they lie, nothing is copied;
 *   - VU1's vertex programs are not run: the batch each one would transform is handed to the graphics chip, whose
 *     vertex shaders (port/3ds/shaders) do that work. The programs are told apart by their size, as on PC;
 *   - a texture upload is only WRITTEN DOWN (where it comes from, where it goes, a number that stands for its content).
 *     The game sends the same megabytes to the same places in every frame; the bytes are moved into GS memory only
 *     when a texture is decoded that has not been seen before.
 */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gs3.h"

GsRegs G;
ListStats gList;

/* --------------------------------------------------------------------------------- GS memory and its pixel order */
static uint32_t *sVram; /* 4 MB */
static const uint8_t kBlock32[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
static const uint8_t kBlock16[8][4] = {{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15}, {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};
static const uint8_t kBlock16S[8][4] = {{0, 2, 16, 18}, {1, 3, 17, 19}, {8, 10, 24, 26}, {9, 11, 25, 27}, {4, 6, 20, 22}, {5, 7, 21, 23}, {12, 14, 28, 30}, {13, 15, 29, 31}};
static const uint8_t kCol32[8] = {0, 1, 4, 5, 8, 9, 12, 13};
static const uint8_t kCol16[2][16] = {{0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27}, {4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31}};
static const uint8_t kCol8[4][16] = {{0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54}, {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62},
                                     {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23}, {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31}};
static const uint8_t kCol4[4][32] = {
    {0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110},
    {16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126},
    {65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47},
    {81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63}};
/* where the pixel (x, y) of a page lies inside it, in pixels of its own size */
static uint16_t sIn32[32][64], sIn16[2][64][64], sIn8[64][128], sIn4[128][128];

static void tables_init(void) {
    int x, y;
    for (y = 0; y < 128; y++) {
        for (x = 0; x < 128; x++) {
            int odd = ((y >> 2) & 1) << 2; /* (odd columns exchange the halves of every group of eight) */
            if (y < 32 && x < 64) {
                sIn32[y][x] = (uint16_t)((kBlock32[y >> 3][x >> 3] << 6) + kCol32[x & 7] + (y & 1) * 2 + ((y & 7) >> 1) * 16);
            }
            if (y < 64 && x < 64) {
                int c = kCol16[y & 1][x & 15] + ((y & 7) >> 1) * 32;
                sIn16[0][y][x] = (uint16_t)((kBlock16[y >> 3][x >> 4] << 7) + c);
                sIn16[1][y][x] = (uint16_t)((kBlock16S[y >> 3][x >> 4] << 7) + c);
            }
            if (y < 64) {
                sIn8[y][x] = (uint16_t)((kBlock32[y >> 4][x >> 4] << 8) + kCol8[y & 3][(x & 15) ^ odd] + ((y & 15) >> 2) * 64);
            }
            sIn4[y][x] = (uint16_t)((kBlock16[y >> 4][x >> 5] << 9) + kCol4[y & 3][(x & 31) ^ odd] + ((y & 15) >> 2) * 128);
        }
    }
}

static int psm_bits(uint32_t psm) {
    switch (psm & 0x3F) {
    case 0x01: case 0x31: return 24;
    case 0x02: case 0x0A: case 0x32: case 0x3A: return 16;
    case 0x13: case 0x1B: return 8;
    case 0x14: case 0x24: case 0x2C: return 4;
    default: return 32;
    }
}

/* A buffer as its blocks of 256 bytes: how many pixels one covers, and the number of the block at a cell. */
static void cell_size(uint32_t psm, uint32_t *w, uint32_t *h) {
    int b = psm_bits(psm);
    *w = b == 4 ? 32 : b >= 24 ? 8 : 16;
    *h = b == 4 || b == 8 ? 16 : 8;
}
static uint32_t block_at(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t cx, uint32_t cy) {
    uint32_t n;
    if (bw == 0) { bw = 1; }
    switch (psm) {
    case 0x02: n = (cy >> 3) * bw * 32 + (cx >> 2) * 32 + kBlock16[cy & 7][cx & 3]; break;
    case 0x0A: n = (cy >> 3) * bw * 32 + (cx >> 2) * 32 + kBlock16S[cy & 7][cx & 3]; break;
    case 0x13: n = (cy >> 2) * (bw >> 1) * 32 + (cx >> 3) * 32 + kBlock32[cy & 3][cx & 7]; break;
    case 0x14: n = (cy >> 3) * (bw >> 1) * 32 + (cx >> 2) * 32 + kBlock16[cy & 7][cx & 3]; break;
    default: n = (cy >> 2) * bw * 32 + (cx >> 3) * 32 + (kBlock32[cy & 3][cx & 7] ^ ((psm & 0x30) == 0x30 ? 0x18 : 0)); break;
    }
    return (bp + n) & 0x3FFF;
}

/* ------------------------------------------------------------------------------------------------ texture uploads */
#define SEGS 8
typedef struct {
    uint32_t bp, bw, psm, x, y, w, h, bytes;  /* where it goes */
    uint32_t lo, hi;                          /* the blocks it lies between */
    uint32_t hash;                            /* its content when it was sent */
    int segs, dense;                          /* dense: it covers every block from lo to hi; segs -1: a rectangle painted
                                                 over what is there (paint_memory), x y w h its corners */
    struct { const uint8_t *p; uint32_t n; } seg[SEGS];
} Upload;
typedef struct { uint32_t c, mask, mode, fix, mix; } Paint; /* (kept in the place of seg) */
#define PENDING 256
static Upload sSlot[PENDING];
static uint8_t sPend[PENDING], sFreeSlot[PENDING]; /* the slots in use, in the order they were sent, and the free ones */
static int sFreeCount;   /* written down, not carried out; oldest first */
static int sPendCount;
static uint32_t sGen[0x4000];   /* per block: a number for its content */
static Upload sUp;              /* the transfer in progress */
static uint32_t sUpHave;        /* bytes of it received */
static int sUpOn, sUpNow;       /* sUpNow: too many pieces, it is being written directly */

static void write_pixels(const Upload *u, uint32_t from, const uint8_t *p, uint32_t bytes) {
    uint32_t bits = (uint32_t)psm_bits(u->psm), total = u->w * u->h, at = (uint32_t)((uint64_t)from * 8 / bits), count = bytes * 8 / bits, i = 0;
    uint32_t bw = u->bw ? u->bw : 1;
    uint8_t *v8 = (uint8_t *)sVram;
    uint16_t *v16 = (uint16_t *)sVram;

    gList.written++;
    gList.writtenBytes += bytes;
    if (at + count > total) { count = total - at; }
    while (i < count) {
        uint32_t col = (at + i) % u->w, y = u->y + (at + i) / u->w, x = u->x + col, run = u->w - col, j;
        if (run > count - i) { run = count - i; }
        switch (u->psm) {
        case 0x13: {
            const uint16_t *in = sIn8[y & 63];
            uint32_t base = (u->bp + (y >> 6) * 32 * (bw >> 1)) << 8;
            for (j = 0; j < run; j++, x++) { v8[(base + ((x >> 7) << 13) + in[x & 127]) & 0x3FFFFF] = p[i + j]; }
            break;
        }
        case 0x14: {
            const uint16_t *in = sIn4[y & 127];
            uint32_t base = (u->bp + (y >> 7) * 32 * (bw >> 1)) << 9;
            for (j = 0; j < run; j++, x++) {
                uint32_t a = base + ((x >> 7) << 14) + in[x & 127], k = i + j, c = (p[k >> 1] >> ((k & 1) * 4)) & 15;
                uint8_t *o = &v8[(a >> 1) & 0x3FFFFF];
                *o = (a & 1) ? (uint8_t)((*o & 0x0F) | c << 4) : (uint8_t)((*o & 0xF0) | c);
            }
            break;
        }
        case 0x02: case 0x0A: {
            const uint16_t *in = sIn16[u->psm == 0x0A][y & 63], *s = (const uint16_t *)p + i;
            uint32_t base = (u->bp + (y >> 6) * 32 * bw) << 7;
            for (j = 0; j < run; j++, x++) { v16[(base + ((x >> 6) << 12) + in[x & 63]) & 0x1FFFFF] = s[j]; }
            break;
        }
        case 0x01: case 0x31: {
            uint32_t base = (u->bp + (y >> 5) * 32 * bw) << 6, zx = u->psm == 0x31 ? 0x18 << 6 : 0;
            for (j = 0; j < run; j++, x++) {
                const uint8_t *s = p + (i + j) * 3;
                uint32_t *o = &sVram[(base + ((x >> 6) << 11) + (sIn32[y & 31][x & 63] ^ zx)) & 0xFFFFF];
                *o = (*o & 0xFF000000u) | s[0] | s[1] << 8 | s[2] << 16;
            }
            break;
        }
        case 0x00: {
            const uint16_t *in = sIn32[y & 31];
            const uint32_t *s = (const uint32_t *)p + i;
            uint32_t base = (u->bp + (y >> 5) * 32 * bw) << 6;
            if (((x | run) & 7) == 0) { /* whole pairs of columns: the usual case */
                for (j = 0; j < run; j += 2, x += 2) {
                    uint32_t *o = &sVram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF];
                    o[0] = s[j]; o[1] = s[j + 1];
                }
            } else {
                for (j = 0; j < run; j++, x++) { sVram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF] = s[j]; }
            }
            break;
        }
        default: gList.unknown++; return;
        }
        i += run;
    }
}

static uint32_t hash_words(uint32_t h, const uint8_t *p, uint32_t bytes) {
    const uint32_t *w = (const uint32_t *)p;
    uint32_t n = bytes / 4, step = 1, i = 0;
    if (n > 1024) { /* a picture: 256 words spread over it (a palette or a small one: every word) */
        step = n / 256 | 1;
    }
    if (step == 1) {
        uint32_t k = 0x9747B28Cu;
        for (i = 0; i + 4 <= n; i += 4) { h = (h ^ w[i]) * 0x01000193u + (w[i + 1] >> 7); k = (k ^ w[i + 2]) * 0x01000193u + w[i + 1]; h ^= w[i + 3] >> 11; k += w[i + 3]; }
        h ^= k >> 13 ^ k << 19;
    }
    for (; i < n; i += step) { h = (h ^ w[i]) * 0x01000193u; h ^= h >> 15; }
    return h ^ h >> 15;
}
/* The same megabytes come from the same places frame after frame, and reading them all again is most of a texture's cost.
   So a block's number is put together from four quarters (its lines of memory dealt out in turn), and while the block keeps
   coming one quarter a frame is looked at: a change is noticed after four frames at the most. */
static uint32_t quarter_hash(const uint32_t *w, uint32_t n, uint32_t part) {
    uint32_t h = 0x811C9DC5u ^ part, k = 0x9747B28Cu, i;
    if (n > 1024) { /* a picture: 256 words spread over it */
        uint32_t step = n / 256 | 1;
        for (i = part * step; i < n; i += 4 * step) { h = (h ^ w[i]) * 0x01000193u; h ^= h >> 15; }
        return h;
    }
    for (i = part * 8; i + 8 <= n; i += 32) {
        h = (h ^ w[i]) * 0x01000193u + (w[i + 1] >> 7); k = (k ^ w[i + 2]) * 0x01000193u + w[i + 1]; h ^= w[i + 3] >> 11; k += w[i + 3];
        h = (h ^ w[i + 4]) * 0x01000193u + (w[i + 5] >> 7); k = (k ^ w[i + 6]) * 0x01000193u + w[i + 5]; h ^= w[i + 7] >> 11; k += w[i + 7];
    }
    if (part == 3) { for (i = n & ~7u; i < n; i++) { h = (h ^ w[i]) * 0x01000193u; h ^= h >> 15; } }
    return h ^ k >> 13 ^ k << 19;
}
static uint32_t sLists;         /* lists read so far */
static uint32_t block_hash(const uint8_t *p, uint32_t bytes, int quick) {
    static struct { const uint8_t *p; uint32_t n, list, hash, part[4]; } memo[1024];
    uint32_t m = (((uint32_t)(uintptr_t)p >> 4 ^ bytes * 31) * 0x9E3779B1u) >> 22, n = bytes / 4, part[4], h = 0x811C9DC5u, i;
    int known = memo[m].p == p && memo[m].n == bytes && sLists - memo[m].list <= 1;
    if (quick && known && quarter_hash((const uint32_t *)p, n, sLists & 3) == memo[m].part[sLists & 3]) {
        memo[m].list = sLists;
        return memo[m].hash;
    }
    for (i = 0; i < 4; i++) { part[i] = quarter_hash((const uint32_t *)p, n, i); h = (h ^ part[i]) * 0x01000193u; h ^= h >> 15; }
    if (quick) {
        memo[m].p = p; memo[m].n = bytes; memo[m].list = sLists; memo[m].hash = h;
        memcpy(memo[m].part, part, sizeof(part));
    }
    return h;
}
static uint32_t upload_hash(const Upload *u, int quick) {
    uint32_t h = 0x811C9DC5u ^ u->bytes ^ u->w << 20;
    int k;
    for (k = 0; k < u->segs; k++) {
        h = (h ^ (u->seg[k].n < 1024 ? hash_words(h, u->seg[k].p, u->seg[k].n) : block_hash(u->seg[k].p, u->seg[k].n, quick))) * 0x01000193u;
        if (u->seg[k].n > 4096) { h = (h ^ (uint32_t)(uintptr_t)u->seg[k].p) * 0x01000193u; } /* (not all of it was read) */
    }
    return h;
}

static uint32_t sEpoch = 1; /* moves on when the content of a block does */
static void paint_out(const Upload *u);
static void carry_out(int k) {
    Upload *u = &sSlot[sPend[k]];
    uint32_t at = 0;
    int s;
    if (u->segs < 0) { paint_out(u); u->segs = 0; return; }
    if (upload_hash(u, 0) != u->hash) { /* the game has reused the memory it was sent from: too late */
        gList.unknown++;
    } else {
        for (s = 0; s < u->segs; s++) { write_pixels(u, at, u->seg[s].p, u->seg[s].n); at += u->seg[s].n; }
    }
    u->segs = 0;
}
/* A set of blocks of GS memory. */
static uint32_t sSet[0x4000 / 32];
static int set_any(uint32_t lo, uint32_t hi) {
    uint32_t i = lo >> 5, e = hi >> 5, first = ~0u << (lo & 31), last = ~0u >> (31 - (hi & 31));
    if (i == e) { return (sSet[i] & first & last) != 0; }
    if (sSet[i] & first) { return 1; }
    for (i++; i < e; i++) { if (sSet[i] != 0) { return 1; } }
    return (sSet[e] & last) != 0;
}
static int set_all(uint32_t lo, uint32_t hi) {
    uint32_t i = lo >> 5, e = hi >> 5, first = ~0u << (lo & 31), last = ~0u >> (31 - (hi & 31));
    if (i == e) { return (~sSet[i] & first & last) == 0; }
    if (~sSet[i] & first) { return 0; }
    for (i++; i < e; i++) { if (~sSet[i] != 0) { return 0; } }
    return (~sSet[e] & last) == 0;
}
static void set_add(uint32_t lo, uint32_t hi) {
    uint32_t i = lo >> 5, e = hi >> 5, first = ~0u << (lo & 31), last = ~0u >> (31 - (hi & 31));
    if (i == e) { sSet[i] |= first & last; return; }
    sSet[i] |= first;
    for (i++; i < e; i++) { sSet[i] = ~0u; }
    sSet[e] |= last;
}
/* Brings the blocks lo..hi of GS memory up to date: the uploads that touch them, and those before that touch what
   these touch, in the order they were sent. */
static void bring_in(uint32_t lo, uint32_t hi) {
    uint8_t mark[PENDING];
    int i, n, any = 0;
    for (i = sPendCount - 1; i >= 0; i--) {
        const Upload *u = &sSlot[sPend[i]];
        if (any) { mark[i] = set_any(u->lo, u->hi) != 0; if (mark[i]) { set_add(u->lo, u->hi); } continue; }
        mark[i] = u->lo <= hi && u->hi >= lo;
        if (mark[i]) { any = 1; memset(sSet, 0, sizeof(sSet)); set_add(lo, hi); set_add(u->lo, u->hi); }
    }
    if (!any) { return; }
    for (i = n = 0; i < sPendCount; i++) {
        if (mark[i]) { carry_out(i); sFreeSlot[sFreeCount++] = sPend[i]; } else { sPend[n++] = sPend[i]; }
    }
    sPendCount = n;
}
/* A place among those written down, the newest. First, when there is none: what later ones cover together is not needed. */
static Upload *pend_new(void) {
    int i, n;
    if (sPendCount == PENDING) {
        uint8_t keep[PENDING];
        memset(sSet, 0, sizeof(sSet));
        for (i = sPendCount - 1; i >= 0; i--) {
            const Upload *u = &sSlot[sPend[i]];
            keep[i] = !set_all(u->lo, u->hi);
            if (keep[i] && u->segs >= 0 && u->dense) { set_add(u->lo, u->hi); }
        }
        for (i = n = 0; i < sPendCount; i++) { if (keep[i]) { sPend[n++] = sPend[i]; } else { sFreeSlot[sFreeCount++] = sPend[i]; } }
        sPendCount = n;
    }
    if (sPendCount == PENDING) { bring_in(sSlot[sPend[0]].lo, sSlot[sPend[0]].hi); }
    if (sFreeCount == 0 && sPendCount == 0) { for (i = 0; i < PENDING; i++) { sFreeSlot[sFreeCount++] = (uint8_t)i; } }
    sPend[sPendCount] = sFreeSlot[--sFreeCount];
    return &sSlot[sPend[sPendCount++]];
}

static struct { uint32_t lo, rgb; } sFlash; /* what is added to a fighter's palette (paint_memory): the first of its 64 blocks */
static void upload_begin(uint64_t dir) {
    uint32_t cw, ch, x, y, n = 0;
    sUpOn = 0;
    if ((dir & 3) != 0) {
        if ((dir & 3) == 2) { gList.unknown++; }
        return;
    }
    memset(&sUp, 0, offsetof(Upload, seg));
    sUp.bp = (G.bitbltbuf >> 32) & 0x3FFF; sUp.bw = (G.bitbltbuf >> 48) & 0x3F; sUp.psm = (G.bitbltbuf >> 56) & 0x3F;
    sUp.x = (G.trxpos >> 32) & 0x7FF; sUp.y = (G.trxpos >> 48) & 0x7FF;
    sUp.w = G.trxreg & 0xFFF; sUp.h = (G.trxreg >> 32) & 0xFFF;
    if (sUp.w == 0 || sUp.h == 0) { return; }
    sUp.bytes = sUp.w * sUp.h * (uint32_t)psm_bits(sUp.psm) / 8;
    {   /* the blocks it covers; a frame sends the same few hundred again and again */
        static struct { uint64_t buf, pos, reg; uint32_t lo, hi, dense; } memo[128];
        uint32_t m = (((uint32_t)(G.bitbltbuf >> 32) ^ (uint32_t)G.trxreg * 97 ^ (uint32_t)(G.trxreg >> 32) * 31) * 0x9E3779B1u) >> 25;
        if (memo[m].buf == G.bitbltbuf && memo[m].pos == G.trxpos && memo[m].reg == G.trxreg) {
            sUp.lo = memo[m].lo; sUp.hi = memo[m].hi; sUp.dense = (int)memo[m].dense;
        } else {
            cell_size(sUp.psm, &cw, &ch);
            sUp.lo = 0x3FFF;
            for (y = sUp.y / ch; y <= (sUp.y + sUp.h - 1) / ch; y++) {
                for (x = sUp.x / cw; x <= (sUp.x + sUp.w - 1) / cw; x++, n++) {
                    uint32_t b = block_at(sUp.bp, sUp.bw, sUp.psm, x, y);
                    if (b < sUp.lo) { sUp.lo = b; }
                    if (b > sUp.hi) { sUp.hi = b; }
                }
            }
            sUp.dense = n == sUp.hi - sUp.lo + 1 && sUp.x % cw == 0 && sUp.y % ch == 0 && sUp.w % cw == 0 && sUp.h % ch == 0;
            memo[m].buf = G.bitbltbuf; memo[m].pos = G.trxpos; memo[m].reg = G.trxreg;
            memo[m].lo = sUp.lo; memo[m].hi = sUp.hi; memo[m].dense = (uint32_t)sUp.dense;
        }
    }
    if (sFlash.rgb != 0 && sUp.lo < sFlash.lo + 64 && sUp.hi >= sFlash.lo) { sFlash.rgb = 0; G.dirty = 1; } /* (the next fighter's palette) */
    sUpHave = 0;
    sUpNow = 0;
    sUpOn = 1;
}

static void upload_done(void) {
    uint32_t cw, ch, x, y, n = 0;
    int i, k;
    sUpOn = 0;
    gList.uploads++;
    gList.uploadBytes += sUp.bytes;
    if (!sUpNow) { sUp.hash = upload_hash(&sUp, 1); }
    if (sUp.dense) {
        uint32_t *p = &sGen[sUp.lo], *e = &sGen[sUp.hi], g = sUp.hash, d = 0;
        for (; p <= e; p++, g += 0x9E3779B1u) { d |= *p ^ (g & 0x7FFFFFFFu); *p = g & 0x7FFFFFFFu; }
        if (d != 0) { sEpoch++; G.dirty = 1; } /* (the texture in use may be another one now) */
    } else {
    cell_size(sUp.psm, &cw, &ch);
    for (y = sUp.y / ch; y <= (sUp.y + sUp.h - 1) / ch; y++) {
        for (x = sUp.x / cw; x <= (sUp.x + sUp.w - 1) / cw; x++, n++) {
            uint32_t b = block_at(sUp.bp, sUp.bw, sUp.psm, x, y), g = (sUp.hash + n * 0x9E3779B1u) & 0x7FFFFFFFu;
            /* A block's first pixels stand for the whole of it (a palette of 16 colours fills a quarter of one); what
               comes in the middle of a block is added to what was there. */
            if ((x == sUp.x / cw && sUp.x % cw != 0) || (y == sUp.y / ch && sUp.y % ch != 0)) { g = ((sGen[b] * 31) ^ g) & 0x7FFFFFFFu; }
            if (sGen[b] != g) { sGen[b] = g; sEpoch++; G.dirty = 1; }
        }
    }
    }
    if (sUpNow) { return; }
    if (sUp.dense) { /* what it covers whole is not needed any more */
        for (i = k = 0; i < sPendCount; i++) {
            const Upload *u = &sSlot[sPend[i]];
            if (u->lo >= sUp.lo && u->hi <= sUp.hi) { sFreeSlot[sFreeCount++] = sPend[i]; } else { sPend[k++] = sPend[i]; }
        }
        sPendCount = k;
    }
    memcpy(pend_new(), &sUp, offsetof(Upload, seg) + sizeof(sUp.seg[0]) * (unsigned)sUp.segs);
}

static void upload_data(const uint8_t *p, uint32_t bytes) {
    if (!sUpOn) { return; }
    if (bytes > sUp.bytes - sUpHave) { bytes = sUp.bytes - sUpHave; }
    if (!sUpNow && sUp.segs == SEGS) { /* in too many pieces to write down: at once */
        uint32_t at = 0;
        int s;
        bring_in(sUp.lo, sUp.hi);
        sUp.hash = upload_hash(&sUp, 1);
        for (s = 0; s < sUp.segs; s++) { write_pixels(&sUp, at, sUp.seg[s].p, sUp.seg[s].n); at += sUp.seg[s].n; }
        sUpNow = 1;
    }
    if (sUpNow) {
        sUp.hash = hash_words(sUp.hash, p, bytes);
        write_pixels(&sUp, sUpHave, p, bytes);
    } else if (sUp.segs > 0 && sUp.seg[sUp.segs - 1].p + sUp.seg[sUp.segs - 1].n == p) {
        sUp.seg[sUp.segs - 1].n += bytes;
    } else {
        sUp.seg[sUp.segs].p = p;
        sUp.seg[sUp.segs++].n = bytes;
    }
    sUpHave += bytes;
    if (sUpHave >= sUp.bytes) { upload_done(); }
}

/* Everything written down is carried out: its source is about to go away (uploads outside a frame's list). */
static void uploads_settle(void) { bring_in(0, 0x3FFF); }

void Gs3_MarkDrawn(uint32_t fbp, int here) {
    uint32_t *g = &sGen[(fbp * 32) & 0x3FFF], v = here ? GS3_DRAWN + (fbp & 0x1FF) : GS3_DRAWN + 0x1FF;
    if (*g != v) { *g = v; sEpoch++; G.dirty = 1; }
}

/* A texture's blocks, listed once for each place and shape: the number of what is in them is asked for all the time. */
static uint32_t tex_blocks(uint64_t t0, uint32_t *lo, uint32_t *hi) {
    static struct { uint64_t key; uint32_t lo, hi, n; uint16_t *b; } memo[1024];
    uint64_t key = (t0 & 0x3FFFFFFFFull) | 1ull << 63;
    uint32_t m = (((uint32_t)key ^ (uint32_t)(t0 >> 30 & 15) * 0x101) * 0x9E3779B1u) >> 22, h = 0x811C9DC5u, i;
    const uint16_t *b;
    if (memo[m].key != key) {
        uint32_t bp = t0 & 0x3FFF, bw = (t0 >> 14) & 0x3F, psm = (t0 >> 20) & 0x3F, tw = 1u << ((t0 >> 26) & 15), th = 1u << ((t0 >> 30) & 15), cw, ch, x, y;
        uint16_t *o;
        if (tw > 1024) { tw = 1024; }
        if (th > 1024) { th = 1024; }
        cell_size(psm, &cw, &ch);
        free(memo[m].b);
        o = memo[m].b = malloc(((tw + cw - 1) / cw) * ((th + ch - 1) / ch) * 2);
        memo[m].key = 0; memo[m].n = 0; memo[m].lo = 0x3FFF; memo[m].hi = 0;
        if (o == NULL) { *lo = 0; *hi = 0x3FFF; return h; }
        for (y = 0; y < th; y += ch) {
            for (x = 0; x < tw; x += cw) {
                uint32_t k = block_at(bp, bw, psm, x / cw, y / ch);
                *o++ = (uint16_t)k;
                if (k < memo[m].lo) { memo[m].lo = k; }
                if (k > memo[m].hi) { memo[m].hi = k; }
            }
        }
        memo[m].n = (uint32_t)(o - memo[m].b);
        memo[m].key = key;
    }
    b = memo[m].b;
    for (i = 0; i < memo[m].n; i++) { h = (h ^ sGen[b[i]]) * 0x01000193u + 1; }
    *lo = memo[m].lo; *hi = memo[m].hi;
    return h;
}
uint32_t Gs3_TexGen(uint64_t t0) {
    static struct { uint64_t t0; uint32_t epoch, gen; } memo[256];
    uint32_t lo, hi, psm = (t0 >> 20) & 0x3F, first = sGen[t0 & 0x3FFF], h, k;
    int m = (int)((((uint32_t)t0 ^ (uint32_t)(t0 >> 32) * 31) * 0x9E3779B1u) >> 24);
    if (first >= GS3_DRAWN) { return first; }
    if (memo[m].epoch == sEpoch && memo[m].t0 == t0) { return memo[m].gen; }
    h = tex_blocks(t0, &lo, &hi);
    if (psm_bits(psm) <= 8) {
        uint32_t cb = (t0 >> 37) & 0x3FFF;
        for (k = 0; k < (psm_bits(psm) == 8 ? 4u : 1u); k++) { h = (h ^ sGen[(cb + k) & 0x3FFF]) * 0x01000193u + 7; }
    }
    memo[m].t0 = t0; memo[m].epoch = sEpoch; memo[m].gen = h & 0x7FFFFFFFu;
    return memo[m].gen;
}

static uint32_t vram_get(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y) {
    if (bw == 0) { bw = 1; }
    if (psm == 0x02 || psm == 0x0A) {
        uint32_t a = ((bp + (y >> 6) * 32 * bw) << 7) + ((x >> 6) << 12) + sIn16[psm == 0x0A][y & 63][x & 63];
        return ((uint16_t *)sVram)[a & 0x1FFFFF];
    }
    return sVram[(((bp + (y >> 5) * 32 * bw) << 6) + ((x >> 6) << 11) + sIn32[y & 31][x & 63]) & 0xFFFFF];
}
/* A stored colour as the 3DS has its RGBA8 texels (R on top), alpha doubled. */
static uint32_t expand(uint32_t c, uint32_t psm, uint64_t texa) {
    uint32_t r, g, b, a;
    if (psm == 0x02 || psm == 0x0A) {
        r = (c & 31) << 3; g = (c >> 5 & 31) << 3; b = (c >> 10 & 31) << 3;
        a = (c & 0x8000) ? (texa >> 32) & 0xFF : ((texa >> 15) & 1) && (c & 0x7FFF) == 0 ? 0 : texa & 0xFF;
    } else {
        r = c & 0xFF; g = c >> 8 & 0xFF; b = c >> 16 & 0xFF;
        a = psm == 0x01 ? (((texa >> 15) & 1) && (c & 0xFFFFFF) == 0 ? 0 : texa & 0xFF) : c >> 24;
    }
    a = a >= 0x80 ? 255 : a * 2;
    return r << 24 | g << 16 | b << 8 | a;
}

static const uint8_t kMorton[8] = {0, 1, 4, 5, 16, 17, 20, 21};

/* The palette of the texture being decoded, already in the format chosen for it. */
static uint32_t sLut[256];
static uint32_t pack(uint32_t c, int fmt) {
    switch (fmt) {
    case TEX_565: return (c >> 27) << 11 | (c >> 18 & 0x3F) << 5 | (c >> 11 & 0x1F);
    case TEX_5551: return (c >> 27) << 11 | (c >> 19 & 0x1F) << 6 | (c >> 11 & 0x1F) << 1 | (c >> 7 & 1);
    case TEX_LA8: return (c >> 24) << 8 | (c & 0xFF);
    default: return c;
    }
}
/* 16 bits a texel wherever they can hold the picture: textures are most of the memory the picture takes. */
int Gs3_Format(uint64_t t0, uint64_t texa) {
    uint32_t cb = (t0 >> 37) & 0x3FFF, cpsm = (t0 >> 51) & 15, psm = (t0 >> 20) & 0x3F, bits = (uint32_t)psm_bits(psm), lo, hi, i, solid = 1, cut = 1, gray = 1;
    int fmt;

    tex_blocks(t0, &lo, &hi);
    bring_in(lo, hi);
    if (bits > 8) { return psm == 1 && (texa & 0xFF) >= 0x80 && !((texa >> 15) & 1) ? TEX_565 : psm == 2 || psm == 0x0A ? TEX_5551 : TEX_8888; }
    bring_in(cb, (cb + 3) & 0x3FFF);
    for (i = 0; i < (1u << bits); i++) {
        uint32_t n = bits == 8 ? (i & 0xE7) | (i & 8) << 1 | (i & 0x10) >> 1 : i, c, a, d;
        c = sLut[i] = expand(bits == 8 ? vram_get(cb, 1, cpsm, n & 15, n >> 4) : vram_get(cb, 1, cpsm, i & 7, i >> 3), cpsm, texa);
        a = c & 0xFF;
        if (a < 0xF8) { solid = 0; if (a > 4) { cut = 0; } }
        d = ((c >> 24) - (c >> 16 & 0xFF) + 6) | ((c >> 24) - (c >> 8 & 0xFF) + 6);
        if (d > 15) { gray = 0; }
    }
    fmt = gray ? TEX_LA8 : solid ? TEX_565 : cut ? TEX_5551 : TEX_8888;
    for (i = 0; i < (1u << bits); i++) { sLut[i] = pack(sLut[i], fmt); }
    return fmt;
}

void Gs3_Decode(uint64_t t0, uint64_t texa, uint32_t w, uint32_t h, int fmt, void *out) {
    uint32_t bp = t0 & 0x3FFF, bw = (t0 >> 14) & 0x3F, psm = (t0 >> 20) & 0x3F, tw = 1u << ((t0 >> 26) & 15), th = 1u << ((t0 >> 30) & 15);
    uint32_t bits = (uint32_t)psm_bits(psm), x, y, i;
    const uint8_t *v8 = (const uint8_t *)sVram;

    if (bw == 0) { bw = 1; }
    if (bits <= 8 && tw >= 8 && th >= 8 && w == tw && h == th) { /* nearly all: tile by tile, in the order the 3DS keeps them */
        static uint16_t *order[2]; /* where each texel of each 8 x 8 tile of a GS page lies in it */
        static uint16_t lut[256];
        int four = bits == 4;
        uint32_t ph = four ? 128 : 64, *o32 = out;
        if (order[four] == NULL) {
            uint16_t *o = order[four] = malloc(128 * ph * 2);
            for (y = 0; y < ph; y += 8) {
                for (x = 0; x < 128; x += 8) {
                    for (i = 0; i < 64; i++) {
                        uint32_t tx = (i & 1) | (i >> 1 & 2) | (i >> 2 & 4), ty = 7 - ((i >> 1 & 1) | (i >> 2 & 2) | (i >> 3 & 4));
                        uint32_t a = four ? sIn4[y + ty][x + tx] : 0;
                        *o++ = four ? (uint16_t)(a >> 1 << 3 | (a & 1) << 2) : sIn8[y + ty][x + tx]; /* (the byte, and how far to shift it) */
                    }
                }
            }
        }
        for (i = 0; i < 256; i++) { lut[i] = (uint16_t)sLut[i]; }
        for (y = h; y != 0; ) {
            uint32_t page;
            y -= 8;
            page = (bp + (y / ph) * 32 * (bw >> 1)) << 8;
            for (x = 0; x < w; x += 8) {
                const uint16_t *o = order[four] + ((y & (ph - 1)) * 128 + (x & 127) * 8);
                const uint8_t *q = v8 + ((page + ((x >> 7) << 13)) & 0x3FFFFF);
                if (q > v8 + 0x3FE000) { q = v8; }
                if (four) {
                    if (fmt == TEX_8888) { for (i = 0; i < 64; i++) { uint32_t a = o[i]; *o32++ = sLut[q[a >> 3] >> (a & 7) & 15]; } }
                    else {
                        for (i = 0; i < 64; i += 4) {
                            uint32_t a = o[i], b = o[i + 1], c = o[i + 2], d = o[i + 3];
                            a = lut[q[a >> 3] >> (a & 7) & 15]; b = lut[q[b >> 3] >> (b & 7) & 15]; c = lut[q[c >> 3] >> (c & 7) & 15]; d = lut[q[d >> 3] >> (d & 7) & 15];
                            o32[0] = a | b << 16; o32[1] = c | d << 16;
                            o32 += 2;
                        }
                    }
                } else if (fmt == TEX_8888) {
                    for (i = 0; i < 64; i++) { *o32++ = sLut[q[o[i]]]; }
                } else {
                    for (i = 0; i < 64; i += 4) {
                        uint32_t a = q[o[i]], b = q[o[i + 1]], c = q[o[i + 2]], d = q[o[i + 3]];
                        o32[0] = lut[a] | (uint32_t)lut[b] << 16; o32[1] = lut[c] | (uint32_t)lut[d] << 16;
                        o32 += 2;
                    }
                }
            }
        }
        return;
    }
    for (y = 0; y < h; y++) {
        uint32_t r = h - 1 - y, sy = y & (th - 1), at = (r >> 3) * w * 8 + kMorton[r & 7] * 2;
        for (x = 0; x < w; x += 8, at += 64) { /* one row of a tile */
            uint32_t c[8], sx = x & (tw - 1);
            if (bits == 8) {
                const uint8_t *q = v8 + (((bp + (sy >> 6) * 32 * (bw >> 1)) << 8) + ((sx >> 7) << 13));
                const uint16_t *in = &sIn8[sy & 63][sx & 127];
                if (q >= v8 + 0x400000 - 8192) { q = v8; }
                for (i = 0; i < 8; i++) { c[i] = sLut[q[in[i & (tw - 1)]]]; }
            } else if (bits == 4) {
                uint32_t a = ((bp + (sy >> 7) * 32 * (bw >> 1)) << 9) + ((sx >> 7) << 14);
                const uint16_t *in = &sIn4[sy & 127][sx & 127];
                for (i = 0; i < 8; i++) { uint32_t k = a + in[i & (tw - 1)]; c[i] = sLut[(v8[(k >> 1) & 0x3FFFFF] >> ((k & 1) * 4)) & 15]; }
            } else {
                for (i = 0; i < 8; i++) { c[i] = pack(expand(vram_get(bp, bw, psm, (x + i) & (tw - 1), sy), psm, texa), fmt); }
            }
            if (fmt == TEX_8888) {
                uint32_t *o = (uint32_t *)out + at;
                o[0] = c[0]; o[1] = c[1]; o[4] = c[2]; o[5] = c[3]; o[16] = c[4]; o[17] = c[5]; o[20] = c[6]; o[21] = c[7];
            } else {
                uint16_t *o = (uint16_t *)out + at;
                o[0] = (uint16_t)c[0]; o[1] = (uint16_t)c[1]; o[4] = (uint16_t)c[2]; o[5] = (uint16_t)c[3];
                o[16] = (uint16_t)c[4]; o[17] = (uint16_t)c[5]; o[20] = (uint16_t)c[6]; o[21] = (uint16_t)c[7];
            }
        }
    }
}

void Gs3_DecodeSmall(uint64_t t0, uint64_t texa, uint32_t w, uint32_t h, int small, int fmt, void *out) {
    uint32_t bp = t0 & 0x3FFF, bw = (t0 >> 14) & 0x3F, psm = (t0 >> 20) & 0x3F, bits = (uint32_t)psm_bits(psm), x, y, i, half = 1u << (small - 1);
    const uint8_t *v8 = (const uint8_t *)sVram;
    if (bw == 0) { bw = 1; }
    for (y = 0; y < h; y++) {
        uint32_t r = h - 1 - y, sy = (y << small) + half, at = (r >> 3) * w * 8 + kMorton[r & 7] * 2;
        uint32_t base8 = (bp + (sy >> 6) * 32 * (bw >> 1)) << 8, base4 = (bp + (sy >> 7) * 32 * (bw >> 1)) << 9;
        const uint16_t *in8 = sIn8[sy & 63], *in4 = sIn4[sy & 127];
        for (x = 0; x < w; x += 8, at += 64) { /* one row of a tile */
            static const uint8_t kAt[8] = {0, 1, 4, 5, 16, 17, 20, 21};
            for (i = 0; i < 8; i++) {
                uint32_t sx = ((x + i) << small) + half, c;
                if (bits == 8) { c = sLut[v8[(base8 + ((sx >> 7) << 13) + in8[sx & 127]) & 0x3FFFFF]]; }
                else if (bits == 4) { uint32_t k = base4 + ((sx >> 7) << 14) + in4[sx & 127]; c = sLut[(v8[(k >> 1) & 0x3FFFFF] >> ((k & 1) * 4)) & 15]; }
                else { c = pack(expand(vram_get(bp, bw, psm, sx, sy), psm, texa), fmt); }
                if (fmt == TEX_8888) { ((uint32_t *)out)[at + kAt[i]] = c; } else { ((uint16_t *)out)[at + kAt[i]] = (uint16_t)c; }
            }
        }
    }
}

/* The game paints over its fighters' palettes with rectangles: one alpha for all before a see-through pass, a fade, and the
   yellow or white flash of a blow, which only adds a little of its colour for a fifth of a second. What adds is not
   painted: it is noted, and the chip adds it to what it reads from the textures (Gs3_Flash), or every blow would have
   all of a fighter's textures decoded again for each step of the flash. */
uint32_t Gs3_Flash(uint64_t t0) {
    uint32_t cb = (t0 >> 37) & 0x3FFF;
    return sFlash.rgb != 0 && psm_bits((t0 >> 20) & 0x3F) <= 8 && cb - sFlash.lo < 64 ? sFlash.rgb : 0;
}
static uint32_t paint_mix(uint32_t s, uint32_t d, uint32_t fix, uint32_t mode) { /* the GS's blending, whole */
    uint32_t o = s & 0xFF000000u;
    int i, C = (mode >> 4 & 3) == 0 ? (int)(s >> 24) : (mode >> 4 & 3) == 1 ? (int)(d >> 24) : (int)fix;
    for (i = 0; i < 24; i += 8) {
        int c[4] = {(int)(s >> i & 0xFF), (int)(d >> i & 0xFF), 0, 0};
        int v = (((c[mode & 3] - c[mode >> 2 & 3]) * C) >> 7) + c[mode >> 6 & 3];
        o |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << i;
    }
    return o;
}
static void paint_memory(int ctx, const GsVert *a, const GsVert *b) {
    uint32_t fbp = G.frame[ctx] & 0x1FF, bw = (G.frame[ctx] >> 16) & 0x3F, mask = (uint32_t)(G.frame[ctx] >> 32);
    uint32_t c = b->r | b->g << 8 | b->b << 16 | (uint32_t)b->a << 24, mix = G.prim >> 6 & 1, fix = (uint32_t)(G.alpha[ctx] >> 32) & 0xFF;
    uint32_t how = mix ? ((uint32_t)G.alpha[ctx] & 0xFF) << 8 | fix | 0x10000u : 0;
    int x, y, x0 = (int)a->x, x1 = (int)b->x, y0 = (int)a->y, y1 = (int)b->y;
    if (((G.frame[ctx] >> 24) & 0x3F) != 0 || x0 < 0 || y0 < 0 || x1 > 1024 || y1 > 1024) { return; }
    if (mix && (G.alpha[ctx] & 0xFF) == 0x68 && mask == 0xFF000000u && x0 == 0 && y0 == 0 && x1 >= 64 && y1 >= 64) {
        uint32_t i, o = 0, was = sFlash.lo == fbp * 32 ? sFlash.rgb : 0;
        for (i = 0; i < 24; i += 8) {
            uint32_t v = ((c >> i & 0xFF) * fix >> 7) + (was >> i & 0xFF);
            o |= (v > 255 ? 255 : v) << i;
        }
        sFlash.lo = fbp * 32; sFlash.rgb = o;
        G.dirty = 1;
        return;
    }
    if (x0 >= x1 || y0 >= y1) { return; }
    {   /* written down like an upload: only a texture that is decoded needs it done */
        Upload *u = pend_new();
        Paint *p = (Paint *)u->seg;
        memset(u, 0, offsetof(Upload, seg));
        u->bp = fbp * 32; u->bw = bw; u->x = (uint32_t)x0; u->y = (uint32_t)y0; u->w = (uint32_t)x1; u->h = (uint32_t)y1;
        u->lo = fbp * 32; u->hi = fbp * 32 + ((uint32_t)(y1 - 1) / 32 * bw + (uint32_t)(x1 - 1) / 64) * 32 + 31;
        if (u->hi > 0x3FFF) { u->hi = 0x3FFF; }
        u->segs = -1;
        p->c = c; p->mask = mask; p->mode = (uint32_t)G.alpha[ctx]; p->fix = fix; p->mix = mix;
    }
    for (y = (y0 + 7) & ~7; y < y1; y += 8) {
        for (x = (x0 + 7) & ~7; x < x1; x += 8) {
            uint32_t bn = block_at(fbp * 32, bw, 0, (uint32_t)x >> 3, (uint32_t)y >> 3);
            sGen[bn] = (((sGen[bn] ^ c ^ mask) * 0x01000193u ^ how) * 0x01000193u) & 0x7FFFFFFFu;
        }
    }
    sEpoch++;
    G.dirty = 1;
}
static void paint_out(const Upload *u) {
    const Paint *p = (const Paint *)u->seg;
    uint32_t x, y, old = ~p->c, was = 0;
    for (y = u->y; y < u->h; y++) {
        const uint16_t *in = sIn32[y & 31];
        uint32_t base = (u->bp + (y >> 5) * 32 * u->bw) << 6;
        for (x = u->x; x < u->w; x++) {
            uint32_t *o = &sVram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF], v = p->c;
            if (p->mix) { if (*o != old || (x == u->x && y == u->y)) { old = *o; was = paint_mix(p->c, old, p->fix, p->mode); } v = was; }
            *o = (*o & p->mask) | (v & ~p->mask);
        }
    }
}

/* ------------------------------------------------------------------------------------------- registers and vertices */
static void prim_update(void) {
    G.prim = (G.prmodecont & 1) ? G.primRaw : (G.primRaw & 7) | (G.prmode & 0x7F8); /* (video.c looks for itself whether it is the same: the lists set it back and forth) */
}

static void vertex(uint32_t x, uint32_t y, uint32_t z, int kick) {
    int ctx = (G.prim >> 9) & 1, type = G.prim & 7;
    GsVert *v;

    gList.verts++;
    if (G.vcount == 3) { G.vtx[0] = G.vtx[1]; G.vtx[1] = G.vtx[2]; G.vcount = 2; }
    v = &G.vtx[G.vcount++];
    v->x = (float)((int)x - (int)(G.xyoffset[ctx] & 0xFFFF)) * (1.0f / 16.0f);
    v->y = (float)((int)y - (int)((G.xyoffset[ctx] >> 32) & 0xFFFF)) * (1.0f / 16.0f);
    v->z = z;
    v->r = G.rgbaq & 0xFF; v->g = (G.rgbaq >> 8) & 0xFF; v->b = (G.rgbaq >> 16) & 0xFF; v->a = (G.rgbaq >> 24) & 0xFF;
    memcpy(&v->s, &G.st, 8);
    v->q = G.q;
    v->u = G.uv & 0x3FFF; v->v = (G.uv >> 16) & 0x3FFF;
    switch (type) {
    case 0: G.vcount = 0; break;
    case 1: if (G.vcount == 2) { if (kick) { Video_Prim(1, ctx, G.vtx); } G.vcount = 0; } break;
    case 2: if (G.vcount == 2) { if (kick) { Video_Prim(1, ctx, G.vtx); } G.vtx[0] = G.vtx[1]; G.vcount = 1; } break;
    case 3: if (G.vcount == 3) { if (kick) { Video_Prim(3, ctx, G.vtx); } G.vcount = 0; } break;
    case 4: if (G.vcount == 3 && kick) { Video_Prim(3, ctx, G.vtx); } break;
    case 5: if (G.vcount == 3) { if (kick) { Video_Prim(3, ctx, G.vtx); } G.vtx[1] = G.vtx[2]; G.vcount = 2; } break;
    case 6:
        if (G.vcount == 2) {
            uint32_t g = sGen[((G.frame[ctx] & 0x1FF) * 32) & 0x3FFF];
            if (kick && !(G.prim & 0x10) && ((G.frame[ctx] >> 16) & 0x3F) == 1 && g != 0 && g < GS3_DRAWN) {
                paint_memory(ctx, &G.vtx[0], &G.vtx[1]);
            } else if (kick) {
                Video_Prim(6, ctx, G.vtx);
            }
            G.vcount = 0;
        }
        break;
    default: break;
    }
}

#define SET(reg) do { if ((reg) != d) { (reg) = d; G.dirty = 1; } } while (0)
static void reg_write(uint32_t addr, uint64_t d) {
    gList.regs++;
    switch (addr) {
    case 0x00: if (G.primRaw != d) { G.primRaw = d; prim_update(); } G.vcount = 0; break;
    case 0x01: G.rgbaq = d; { uint32_t q = (uint32_t)(d >> 32); memcpy(&G.q, &q, 4); } break;
    case 0x02: G.st = d; break;
    case 0x03: G.uv = d; break;
    case 0x04: vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)(d >> 32) & 0xFFFFFF, 1); break;
    case 0x05: vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)(d >> 32), 1); break;
    case 0x06: case 0x07: SET(G.tex0[addr - 6]); break;
    case 0x08: case 0x09: SET(G.clamp[addr - 8]); break;
    case 0x0C: vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)(d >> 32) & 0xFFFFFF, 0); break;
    case 0x0D: vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)(d >> 32), 0); break;
    case 0x14: case 0x15: SET(G.tex1[addr - 0x14]); break;
    case 0x16: case 0x17: d = (G.tex0[addr - 0x16] & ~0x1FFFFFE003F00000ull) | (d & 0x1FFFFFE003F00000ull); SET(G.tex0[addr - 0x16]); break;
    case 0x18: case 0x19: SET(G.xyoffset[addr - 0x18]); break;
    case 0x1A: G.prmodecont = d; prim_update(); break;
    case 0x1B: G.prmode = d; prim_update(); break;
    case 0x3B: SET(G.texa); break;
    case 0x40: case 0x41: SET(G.scissor[addr - 0x40]); break;
    case 0x42: case 0x43: SET(G.alpha[addr - 0x42]); break;
    case 0x47: case 0x48: SET(G.test[addr - 0x47]); break;
    case 0x4A: case 0x4B: SET(G.fba[addr - 0x4A]); break;
    case 0x4C: case 0x4D: SET(G.frame[addr - 0x4C]); break;
    case 0x4E: case 0x4F: SET(G.zbuf[addr - 0x4E]); break;
    case 0x50: G.bitbltbuf = d; break;
    case 0x51: G.trxpos = d; break;
    case 0x52: G.trxreg = d; break;
    case 0x53: upload_begin(d); break;
    case 0x7F: Video_Marker((int)d); break; /* not a GS register: the port's marker (port/src/gs_marker.c) */
    default: break;
    }
}

/* -------------------------------------------------------------------------------------------------------------- GIF */
static uint64_t sTagLo, sTagHi;
static uint32_t sLoops, sReg;

void Gs3_Gif(const uint8_t *p, uint32_t qwc) {
    const uint64_t *q = (const uint64_t *)p;

    while (qwc != 0) {
        uint32_t flg, nreg;
        if (sLoops == 0) {
            sTagLo = q[0]; sTagHi = q[1];
            q += 2; qwc--;
            sLoops = sTagLo & 0x7FFF;
            sReg = 0;
            if (sLoops != 0 && ((sTagLo >> 46) & 1) && ((sTagLo >> 58) & 3) == 0) { reg_write(0, (sTagLo >> 47) & 0x7FF); }
            continue;
        }
        flg = (sTagLo >> 58) & 3;
        nreg = (sTagLo >> 60) & 15;
        if (nreg == 0) { nreg = 16; }
        if (flg == 0) {
            while (qwc != 0 && sLoops != 0) {
                uint64_t lo = q[0], hi = q[1];
                switch ((sTagHi >> (4 * sReg)) & 15) {
                case 0x0: reg_write(0, lo & 0x7FF); break;
                case 0x1: G.rgbaq = (lo & 0xFF) | ((lo >> 32) & 0xFF) << 8 | (hi & 0xFF) << 16 | ((hi >> 32) & 0xFF) << 24; break;
                case 0x2: G.st = lo; { uint32_t w = (uint32_t)hi; memcpy(&G.q, &w, 4); } break;
                case 0x3: G.uv = (lo & 0x3FFF) | ((lo >> 32) & 0x3FFF) << 16; break;
                case 0x4: vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)(hi >> 4) & 0xFFFFFF, !((hi >> 47) & 1)); break;
                case 0x5: vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)hi, !((hi >> 47) & 1)); break;
                case 0xC: vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)(hi >> 4) & 0xFFFFFF, 0); break;
                case 0xD: vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)hi, 0); break;
                case 0xE: reg_write((uint32_t)(hi & 0xFF), lo); break;
                case 0xF: break;
                default: reg_write((sTagHi >> (4 * sReg)) & 15, lo); break;
                }
                q += 2; qwc--;
                if (++sReg == nreg) { sReg = 0; sLoops--; }
            }
        } else if (flg == 1) {
            int half;
            for (half = 0; half < 2 && sLoops != 0; half++) {
                uint32_t r = (sTagHi >> (4 * sReg)) & 15;
                if (r < 0xE) { reg_write(r, q[half]); }
                if (++sReg == nreg) { sReg = 0; sLoops--; }
            }
            q += 2; qwc--;
        } else {
            uint32_t n = sLoops < qwc ? sLoops : qwc;
            upload_data((const uint8_t *)q, n * 16);
            q += 2 * n; qwc -= n; sLoops -= n;
        }
    }
}

/* ------------------------------------------------------------------------------------------------------------- VU1 */
/* VU1's memory: the constants really are copied there; a batch of vertices only leaves a note of where it lies. */
static uint32_t sMem[0x1000] __attribute__((aligned(16)));
typedef struct { uint32_t at, n; const uint32_t *p; } Note;
#define NOTES 12
static Note sNote[NOTES];
static int sNotes;
static uint32_t sVersion;       /* moves on when a constant changes */
static uint32_t sProg, sTop, sTops, sBase, sOfst, sDbf, sMode, sCl, sWl, sRow[4];
static int sCalls;              /* MSCNTs since the last MSCAL */

static void note_in(const Note *n) { /* the note's data into the memory after all */
    uint32_t k;
    for (k = 0; k < n->n; k++) { memcpy(&sMem[((n->at + k) & 0x3FF) * 4], n->p + k * 4, 16); }
    gList.copied += n->n;
}
/* n quadwords of VU1 memory at `at`, where they lie together. */
static const uint32_t *vu(uint32_t at, uint32_t n) {
    int i;
    for (i = sNotes - 1; i >= 0; i--) {
        const Note *t = &sNote[i];
        if (at >= t->at && at + n <= t->at + t->n) { return t->p + (at - t->at) * 4; }
        if (at < t->at + t->n && t->at < at + n) { break; } /* in part here, in part elsewhere */
    }
    if (i >= 0) {
        for (i = 0; i < sNotes; i++) { note_in(&sNote[i]); }
        sNotes = 0;
    }
    return &sMem[(at & 0x3FF) * 4];
}

static uint32_t unpack_words(uint32_t cmd, uint32_t num) {
    uint32_t vn = (cmd >> 2) & 3, vl = cmd & 3, n = num ? num : 256, bits = vn == 3 && vl == 3 ? 16 : (32u >> vl) * (vn + 1);
    if (sWl > sCl && sWl != 0) { n = sCl * (n / sWl) + (n % sWl > sCl ? sCl : n % sWl); }
    return (n * bits + 31) / 32;
}

static void unpack(uint32_t cmd, uint32_t num, uint32_t imm, const uint32_t *data) {
    uint32_t n = num ? num : 256, rel = (imm >> 15) & 1, at = ((imm & 0x3FF) + (rel ? sTops : 0)) & 0x3FF, k;

    if ((cmd & 0x0F) != 0x0C || (cmd & 0x10) || sMode != 0 || sCl != sWl) { /* the game sends whole vectors of floats only */
        gList.unknown++;
        return;
    }
    if (rel) {
        if (sNotes == NOTES) {
            note_in(&sNote[0]);
            memmove(&sNote[0], &sNote[1], sizeof(Note) * (NOTES - 1));
            sNotes--;
        }
        sNote[sNotes++] = (Note){at, n, data};
        return;
    }
    if (at + n > 0x400) { n = 0x400 - at; }
    for (k = 0; k < sNotes; k++) {
        if (sNote[k].at < at + n && at < sNote[k].at + sNote[k].n) { vu(0, 0x400); break; } /* (over a batch: never seen) */
    }
    if (memcmp(&sMem[at * 4], data, n * 16) != 0) {
        memcpy(&sMem[at * 4], data, n * 16);
        sVersion++;
    }
}

static uint64_t tag_at(const uint32_t *p) { return p[0] | (uint64_t)p[1] << 32; }

/* A batch's register header: a GIF tag "one A+D register" and its data. */
static void set_reg(const uint32_t *data) { reg_write(data[2] & 0xFF, tag_at(data)); }

static int sLastLayers, sLastKind;
static void draw(int kind, int ctx, const float *v, uint32_t count, uint32_t stride, int flagged, const float *c) {
    if (sLastLayers == 1 && sLastKind == kind && Video_More(v, count, stride, flagged, sVersion)) { return; }
    Video_Layer(0, kind, ctx);
    Video_Strip(1, v, count, stride, flagged, c, sVersion);
    sLastLayers = 1;
    sLastKind = kind;
}

static void run_program(int start) {
    uint32_t top;
    const uint32_t *h;
    uint64_t t;
    uint32_t count;

    sTop = sTops;
    sTops = sDbf ? sBase : sBase + sOfst;
    sDbf ^= 1;
    top = sTop & 0x3FF;
    if (start) { sCalls = 0; return; } /* the programs' set-up only prepares constants, which the shaders do without */
    sCalls++;
    gList.batches++;
    switch (sProg) {
    case 127: case 124: case 99: case 101:
        h = vu(top, 5);
        if (sProg == 99 || sProg == 101) {      /* 2a / 2b: a fighter in one colour, for the shadow */
            static float c[96];
            static uint32_t cv;
            t = tag_at(h + 16);
            count = t & 0x7FFF;
            if (count < 3 || top + 5 + count * 3 > 1024) { break; }
            if (cv != sVersion) {               /* its constants in program 0's places */
                memcpy(&c[0], &sMem[0], 160);
                memcpy(&c[56], &sMem[44], 64);
                memcpy(&c[88], &sMem[40], 16);
                cv = sVersion;
            }
            set_reg(h + 4);
            reg_write(0, (t >> 47) & 0x7FF);
            draw(VU_SKIN, (int)((G.prim >> 9) & 1), (const float *)vu(top + 5, count * 3), count, 48, 2, c);
            break;
        }
        t = tag_at(h + 12);
        count = t & 0x7FFF;
        if (count < 3 || top + 5 + count * 3 > 1024) { break; }
        {
            uint64_t t2 = tag_at(h + 16);
            const float *v = (const float *)vu(top + 5, count * 3);
            if (sProg == 124 && (((const uint32_t *)v)[7] & 0xFFFF) == 0) { break; }
            {   /* the same two layers as the strip before, and nothing written since: into the same group */
                static uint32_t last[7];
                uint32_t now[7] = {h[4], h[5], h[8], h[9], h[13], h[17], sProg};
                if (memcmp(last, now, sizeof(now)) == 0 && sLastLayers == 2 && Video_More(v, count, 48, 0, sVersion)) { break; }
                memcpy(last, now, sizeof(now));
            }
            set_reg(h + 4);
            reg_write(0, (t >> 47) & 0x7FF);
            Video_Layer(0, VU_SKIN, (int)((t >> 56) & 1));
            set_reg(sProg == 124 ? &sMem[26 * 4] : h + 8);
            reg_write(0, (t2 >> 47) & 0x7FF);
            Video_Layer(1, sProg == 124 ? VU_SHINE : VU_TOON, (int)((t2 >> 56) & 1));
            Video_Strip(2, v, count, 48, 0, (const float *)sMem, sVersion);
            sLastLayers = 2;
        }
        break;
    case 399: case 94: case 104: case 451: {
        uint32_t size = sProg == 451 ? 4 : 3;
        if ((sProg == 399 || sProg == 451) && sCalls == 1) { break; } /* the first batch is a header for the program's clipper */
        h = vu(top, 3);
        t = tag_at(h + 8);
        count = t & 0x7FFF;
        if (count < 3 || top + 3 + count * size > 1024) { break; }
        if (sProg != 451) { set_reg(h + 4); }
        reg_write(0, (t >> 47) & 0x7FF);
        if (sProg == 399) {
            draw(VU_STAGE, (int)((t >> 56) & 1), (const float *)vu(top + 3, count * 3), count, 48, 0, (const float *)sMem);
        } else if (sProg == 451) {
            draw(VU_SHADOW, (int)((G.prim >> 9) & 1), (const float *)vu(top + 3, count * 4), count, 64, 1, (const float *)sMem);
        } else {
            static float c[96];
            static uint32_t cv, cp;
            if (cv != sVersion || cp != sProg) {
                memset(c, 0, sizeof(c));
                if (sProg == 94) {              /* 8: animated stage objects */
                    memcpy(&c[0], &sMem[0], 160);
                    memcpy(&c[56], &sMem[40], 64);
                } else {                        /* 7: debris; rigid, one alpha for the piece */
                    memcpy(&c[0], &sMem[0], 64);
                    memcpy(&c[16], &sMem[0], 64);
                    memcpy(&c[56], &sMem[16], 64);
                    memcpy(&c[91], &sMem[12 * 4 + 3], 4);
                }
                c[92] = sProg == 104;
                cv = sVersion; cp = sProg;
            }
            draw(VU_SKINCOL, (int)((t >> 56) & 1), (const float *)vu(top + 3, count * 3), count, 48, sProg == 104, c);
        }
        break;
    }
    default: gList.interpreted++; break;
    }
    /* What this batch left behind is not looked at again: the next one brings its own. */
    {
        int i, k = 0;
        for (i = 0; i < sNotes; i++) {
            if (sNote[i].at < top || sNote[i].at >= top + (sOfst ? sOfst : 0x400)) { sNote[k++] = sNote[i]; }
        }
        sNotes = k;
    }
}

/* A model's chain: one RET tag with batches of a header and vertices, each followed by its call of the program. Read once
   and kept (video.c); from then on only its registers are set, as the batches would have set them. 0: not one of those. */
#define KEPT_BATCHES 1024
static int kept_chain(const uint32_t *tag, uint32_t qwc) {
    int part = sProg == 127 || sProg == 124 || sProg == 99 || sProg == 101, g, layers = 1;
    uint32_t head = part ? 5 : 3;
    const float *consts = (const float *)sMem;
    Kept *k;

    if ((!part && sProg != 399) || sCalls != 0) { return 0; }
    k = Video_Kept(tag);
    if (k == NULL) {
        static KeptBatch b[KEPT_BATCHES];
        const uint32_t *w = tag + 2, *e = tag + 4 + qwc * 4, *h = NULL, *v = NULL;
        int n = 0, calls = 0, ok = 1;
        if (!Video_KeptRoom()) { return 0; }
        while (w < e && ok) {
            uint32_t c = *w++, num = c >> 16 & 0xFF;
            if (c == 0) { continue; }
            if (c >> 24 == 0x6C && (c & 0x8000) && num != 0) {
                if ((c & 0x3FF) == 0 && (num == head || (!part && calls == 0))) { h = w; }
                else if ((c & 0x3FF) == head && v == NULL) { v = w; if (h != NULL && (h[part ? 16 : 8] & 0x7FFF) * 3 > num) { ok = 0; } }
                else { ok = 0; }
                w += num * 4;
            } else if (c >> 24 == 0x17) {
                if (part || calls > 0) { /* (a stage's first batch is a header for the clipper) */
                    if (h == NULL || v == NULL || n == KEPT_BATCHES || (h[part ? 16 : 8] & 0x7FFF) < 3 || (part && ((h[12] ^ h[16]) & 0x7FFF))) { ok = 0; break; }
                    b[n].h = h; b[n].v = (const float *)v; b[n].count = h[part ? 16 : 8] & 0x7FFF;
                    n++;
                }
                calls++;
                h = v = NULL;
            } else { ok = 0; }
        }
        k = Video_Keep(tag, part, b, ok && w == e ? n : 0);
        if (k == NULL) { return 0; }
        k->batches = (uint32_t)calls;
    }
    if (k->bad) { return 0; }
    if (sProg == 99 || sProg == 101) {      /* a fighter in one colour: its constants in program 0's places */
        static float c[96];
        static uint32_t cv;
        if (cv != sVersion) {
            memcpy(&c[0], &sMem[0], 160);
            memcpy(&c[56], &sMem[44], 64);
            memcpy(&c[88], &sMem[40], 16);
            cv = sVersion;
        }
        consts = c;
    }
    for (g = 0; g < k->groups; g++) {
        const uint32_t *h = k->group[g].h;
        if (!part) {
            set_reg(h + 4);
            reg_write(0, h[9] >> 15 & 0x7FF);
            Video_KeptStage(k, &k->group[g], (int)(h[9] >> 24 & 1), consts, sVersion);
            continue;
        }
        set_reg(h + 4);
        if (sProg == 99 || sProg == 101) {
            reg_write(0, h[17] >> 15 & 0x7FF);
            Video_Layer(0, VU_SKIN, (int)((G.prim >> 9) & 1));
        } else {
            reg_write(0, h[13] >> 15 & 0x7FF);
            Video_Layer(0, VU_SKIN, (int)(h[13] >> 24 & 1));
            set_reg(sProg == 124 ? &sMem[26 * 4] : h + 8);
            reg_write(0, h[17] >> 15 & 0x7FF);
            Video_Layer(1, sProg == 124 ? VU_SHINE : VU_TOON, (int)(h[17] >> 24 & 1));
            layers = 2;
        }
        Video_KeptPart(k, &k->group[g], layers, sProg == 124 ? 1 : sProg == 99 || sProg == 101 ? 2 : 0, consts, sVersion);
    }
    sCalls += (int)k->batches;
    gList.batches += k->batches;
    if (k->batches & 1) { sTops = sDbf ? sBase : sBase + sOfst; sDbf ^= 1; }
    sLastLayers = 0;
    return 1;
}

/* ------------------------------------------------------------------------------------------------------------ VIF1 */
static uint32_t sDirect, sCode, sNeed, sHave;
static uint32_t sWait[2048];

static void vif_data(const uint32_t *b) {
    uint32_t c = (sCode >> 24) & 0x7F;
    switch (c) {
    case 0x20: case 0x31: break;
    case 0x30: memcpy(sRow, b, 16); break;
    case 0x4A: sProg = (sCode & 0xFFFF) == 0 ? sNeed / 2 : sProg + sNeed / 2; break; /* (known by its size) */
    default: unpack(c, (sCode >> 16) & 0xFF, sCode & 0xFFFF, b); break;
    }
}

static void vif(const uint32_t *w, uint32_t count) {
    uint32_t i = 0;

    while (i < count) {
        uint32_t cmd, num, imm;
        if (sDirect != 0) {
            uint32_t n = (count - i) / 4 < sDirect ? (count - i) / 4 : sDirect;
            if (n == 0) { break; }
            Gs3_Gif((const uint8_t *)&w[i], n);
            i += n * 4;
            sDirect -= n;
            continue;
        }
        if (sNeed != 0) {
            uint32_t n = count - i;
            if (sHave == 0 && n >= sNeed) { /* its data is all here: used where it lies */
                vif_data(&w[i]);
                i += sNeed;
                sNeed = 0;
                continue;
            }
            if (n > sNeed - sHave) { n = sNeed - sHave; }
            if (sHave + n <= 2048) { memcpy(&sWait[sHave], &w[i], n * 4); }
            sHave += n;
            i += n;
            if (sHave == sNeed) {
                if (sNeed <= 2048) {
                    vif_data(sWait);
                    if (((sCode >> 24) & 0x7F) >= 0x60 && sNotes > 0 && sNote[sNotes - 1].p == sWait) { /* (sWait is reused) */
                        Note t = sNote[--sNotes];
                        vu(0, 0x400);
                        note_in(&t);
                    }
                }
                sNeed = sHave = 0;
            }
            continue;
        }
        sCode = w[i++];
        cmd = (sCode >> 24) & 0x7F; num = (sCode >> 16) & 0xFF; imm = sCode & 0xFFFF;
        if (cmd == 0) { continue; }
        gList.vifs++;
        switch (cmd) {
        case 0x01: sCl = imm & 0xFF; sWl = imm >> 8; break;
        case 0x02: sOfst = imm & 0x3FF; sDbf = 0; sTops = sBase; break;
        case 0x03: sBase = imm & 0x3FF; break;
        case 0x05: sMode = imm & 3; break;
        case 0x14: case 0x15: run_program(1); break;
        case 0x17: run_program(0); break;
        case 0x20: sNeed = 1; break;
        case 0x30: case 0x31: sNeed = 4; break;
        case 0x4A: sNeed = (num ? num : 256) * 2; break;
        case 0x50: case 0x51: sDirect = imm ? imm : 65536; break;
        default: if (cmd >= 0x60) { sNeed = unpack_words(cmd, num); } break;
        }
    }
}

/* ------------------------------------------------------------------------------------------------- the frame's list */
void Gs3_Chain(uint32_t tadr, int tte) {
    uint32_t stack[2], sp = 0;
    int guard;

    sLists++;
    sFlash.rgb = 0;
    for (guard = 0; guard < 100000; guard++) {
        const uint32_t *tag = (const uint32_t *)(uintptr_t)tadr, *data;
        uint32_t qwc, id, addr;
        int end = 0;
        if (tadr < 0x10000u || (tadr & 15) != 0) { gList.unknown++; break; }
        qwc = tag[0] & 0xFFFF; id = (tag[0] >> 28) & 7; addr = tag[1];
        data = tag + 4;
        switch (id) {
        case 0: data = (const uint32_t *)(uintptr_t)addr; end = 1; break;
        case 1: tadr += 16 + qwc * 16; break;
        case 2: tadr = addr; break;
        case 3: case 4: data = (const uint32_t *)(uintptr_t)addr; tadr += 16; break;
        case 5: if (sp < 2) { stack[sp++] = tadr + 16 + qwc * 16; } tadr = addr; break;
        case 6: if (sp > 0) { tadr = stack[--sp]; } else { end = 1; } break;
        default: end = 1; break;
        }
        gList.tags++;
        if (id == 6 && !end && tte && qwc != 0 && sNeed == 0 && sDirect == 0 && kept_chain(tag, qwc)) { continue; }
        if (tte) { vif(tag + 2, 2); }
        if (qwc != 0) {
            if ((uintptr_t)data < 0x10000u) { gList.unknown++; break; }
            vif(data, qwc * 4);
        }
        if (end) { break; }
    }
    sLoops = sReg = sDirect = sNeed = sHave = 0;
    sNotes = 0;
}

void Gs3_ListEnd(void) {}
void Gs3_Settle(void) { uploads_settle(); }

void Gs3_Init(void) {
    sVram = calloc(1, 4 << 20);
    tables_init();
    G.prmodecont = 1;
}
