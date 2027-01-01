/*
 * Sound on the 3DS: the two parts port/src/gs/snd_adx.c and snd_se.c play on a PC, on the console's own mixer (NDSP),
 * which changes the pitch, applies the volumes and mixes 24 channels, so the processor only decodes.
 *   streams  CRI ADX files (music, a stage's background, voice lines, long effects), one channel per player of the game;
 *            read from the card piece by piece, as a song has 5 MB
 *   voices   the effects and shouts of the bank files: the PS2 sound chip's ADPCM, the other 18 channels
 * The formats, the banks' tables and the commands are described in those two files; this one follows them.
 *
 * Two threads on the game's core, both above it: the reader sleeps in the card's reads, the player wakes with every
 * block of the mixer (4.9 ms) and decodes what was used up. Everything shared is under sLock, never held in a read.
 * The mixer is a program for the sound chip: the console's own, if its owner has it in sdmc:/3ds/dspfirm.cdc, else OpenDSP
 * (extern/opendsp). Without a mixer the game gets silent streams of two seconds.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "n3ds.h"
#include "battle/tag_capacity.h"

typedef struct { int stat, paused, left, vol, pan[2]; char path[256]; } PortAdxView; /* port/src/plat_sndstate.c */
extern PortAdxView gPortAdxView[TAG_ADX_CAPACITY];
extern int gPortAdxCount, gPortAdxMusicMode[];
extern unsigned gPortBattleMusicUnlocked;

enum { STOP = 0, PLAYING = 3, PLAYEND = 5 };
#define STREAMS TAG_ADX_CAPACITY
#define VOICES (24 - STREAMS)
#define BANKS (4 + TAG_ACTOR_CAPACITY)
#define FRAME 18               /* bytes of an ADX frame: 32 samples of one channel */
#define RING (36 * 455 * 4)    /* a stream's bytes in memory: 1.2 s of the music */
#define PIECE (RING / 4)       /* read from the card at once */
#define ST_SAMPLES 2048
#define ST_BUFS 4
#define SE_SAMPLES (28 * 40)
#define SE_BUFS 3
#define SPU_SIZE 0x200000      /* the PS2 sound chip's memory */
#define SE_GAIN 0.25f          /* the effects against the music, as snd_se.c */
#define PAN_AUTO (-128)
#define SILENT_BLANKS 120

typedef struct {
    int stat, ready, failed, vol, pan[2], paused; /* ready: the header is read */
    unsigned serial;                              /* counts starts and stops: what the reader brings may be old */
    int part, file;
    char name[64];
    Handle handle;
    int own;                                      /* the handle is this stream's: to be closed */
    u64 base;
    uint32_t size, data, group, rate, total, loopStart, loopEnd, pos;
    int loop, repeat, c1, c2, hist[2][2];         /* repeat: the whole file again and again, if it has no loop of its own */
    uint8_t *ring;
    uint32_t next, wr, rd;                        /* next group to read; groups written and used, ever growing */
    int16_t *pcm;
    ndspWaveBuf wb[ST_BUFS];
    int slot;                                     /* the wave buffer to fill next */
    int mixed[4];                                 /* the volume, pan, mono and pause the mixer has */
} Stream;

typedef struct { int set, paused; uint32_t spu; const uint8_t *hd, *sq; float volume; } Bank;
typedef struct {
    int on, stopping, fresh, paused, bank, id, handle, last, h1, h2, slot;
    uint32_t pos, loopPos;
    unsigned serial;
    float rate, gl, gr;
    int16_t *pcm;
    ndspWaveBuf wb[SE_BUFS];
} Voice;

static Stream sStream[STREAMS];
static Bank sBank[BANKS];
static Voice sVoice[VOICES];
static uint8_t *sSpu;
static LightLock sLock;
static LightEvent sWake, sRead;
static Thread sPlayer, sReader;
static volatile int sOn, sQuit;
static int sMono;
static unsigned sSerial;
SoundCounts gSound;

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static int clamp16(int s) { return s > 32767 ? 32767 : s < -32768 ? -32768 : s; }

static void give(int channel, ndspWaveBuf *w, int16_t *pcm, int samples, int channels) {
    memset(w, 0, sizeof(*w));
    w->data_pcm16 = pcm;
    w->nsamples = (u32)samples;
    DSP_FlushDataCache(pcm, (u32)(samples * channels * 2));
    ndspChnWaveBufAdd(channel, w);
}
static int busy(const ndspWaveBuf *w) { return w->status == NDSP_WBUF_QUEUED || w->status == NDSP_WBUF_PLAYING; }

/* ------------------------------------------------------------------------------------------------- streams */
/* The place of the end, in groups (a frame of each channel) */
static uint32_t end_group(const Stream *p) { return ((p->loop ? p->loopEnd : p->total) + 31) / 32; }

static void header(Stream *p, const uint8_t *h) {
    double z, a, b, c;
    uint32_t start = be16(h + 2) + 4;

    p->ready = 1;
    if (be16(h) != 0x8000 || h[4] != 3 || h[5] != FRAME || h[6] != 4 || h[7] < 1 || h[7] > 2 || be32(h + 8) == 0) {
        p->failed = 1;
        return;
    }
    p->data = start;
    p->group = FRAME * h[7];
    p->rate = be32(h + 8);
    p->total = be32(h + 12);
    if (p->total > (p->size - start) / p->group * 32) { p->total = (p->size - start) / p->group * 32; }
    if (h[0x12] == 4 && start >= 0x38 && be32(h + 0x24) != 0) {
        p->loopStart = be32(h + 0x28);
        p->loopEnd = be32(h + 0x30);
        p->loop = p->loopEnd > p->loopStart && p->loopEnd <= p->total;
    }
    if (!p->loop && p->repeat && p->total >= 32) { p->loopStart = 0; p->loopEnd = p->total; p->loop = 1; }
    z = cos(2.0 * M_PI * be16(h + 16) / p->rate);
    a = M_SQRT2 - z;
    b = M_SQRT2 - 1.0;
    c = (a - sqrt((a + b) * (a - b))) / b;
    p->c1 = (int)(c * 8192.0);
    p->c2 = (int)(c * c * -4096.0);
}

/* What this stream lacks most: its header, or a piece. Returns 1 when something was read. */
static int read_some(Stream *p) {
    uint8_t head[0x40];
    char rel[80];
    unsigned serial;
    Handle handle;
    u64 base;
    uint32_t size, at, n, room;
    uint8_t *to;
    u32 got = 0;
    int own, i;

    LightLock_Lock(&sLock);
    serial = p->serial;
    if (p->stat != PLAYING || p->failed) {
        LightLock_Unlock(&sLock);
        return 0;
    }
    if (!p->ready) {
        if (p->name[0] != '\0') { snprintf(rel, sizeof(rel), "disc/DATA/%s", p->name); } else { snprintf(rel, sizeof(rel), "pzs3us%d/%05d.bin", p->part, p->file); }
        LightLock_Unlock(&sLock);
        i = Files_Stream(rel, &handle, &base, &size, &own) && R_SUCCEEDED(FSFILE_Read(handle, &got, base, head, sizeof(head))) && got == sizeof(head);
        LightLock_Lock(&sLock);
        if (p->serial == serial) {
            p->handle = handle; p->base = base; p->size = size; p->own = i && own;
            if (i) { header(p, head); } else { p->ready = p->failed = 1; }
            if (p->failed) { fprintf(stderr, "3ds: sound: %s cannot be played\n", rel); p->stat = PLAYEND; }
            else {
                gSound.streams++;
                if (gSound.verbose) {
                    fprintf(stderr, "3ds: sound: stream %d: %s, %lu ch, %lu Hz, %.1f s, loop %d, volume %d, pan %d\n", (int)(p - sStream), rel, p->group / FRAME, p->rate,
                            (double)p->total / p->rate, p->loop, p->vol, p->pan[0]);
                }
            }
            own = 0;
        }
        LightLock_Unlock(&sLock);
        if (i && own) { FSFILE_Close(handle); }
        return 1;
    }
    room = RING / p->group - (p->wr - p->rd);
    if (p->loop && p->next >= end_group(p)) { p->next = p->loopStart / 32; }
    n = end_group(p) - p->next;
    at = p->wr % (RING / p->group);
    if (n > PIECE / p->group) { n = PIECE / p->group; }
    if (n > RING / p->group - at) { n = RING / p->group - at; }
    if (p->next >= end_group(p) || room < n) {
        LightLock_Unlock(&sLock);
        return 0;
    }
    to = p->ring + at * p->group;
    base = p->base + p->data + (u64)p->next * p->group;
    handle = p->handle;
    size = n * p->group;
    LightLock_Unlock(&sLock);
    if (R_FAILED(FSFILE_Read(handle, &got, base, to, size)) || got != size) { memset(to + got, 0, size - got); }
    LightLock_Lock(&sLock);
    if (p->serial == serial) {
        p->wr += n;
        p->next += n;
    }
    LightLock_Unlock(&sLock);
    return 1;
}

static void reader_main(void *unused) {
    int i, more;
    (void)unused;
    while (!sQuit) {
        for (more = i = 0; i < STREAMS; i++) { more |= read_some(&sStream[i]); }
        if (more) { LightEvent_Signal(&sWake); } else { LightEvent_WaitTimeout(&sRead, 100000000); }
    }
}

/* Up to ST_SAMPLES samples; stereo files come out mixed as the players' pan says. 0: nothing there (or the end). */
static int adx_decode(Stream *p, int16_t *out) {
    int channels = (int)(p->group / FRAME), n = 0, ch, i, gl[2], gr[2], cap = (int)(RING / p->group);

    for (ch = 0; ch < 2; ch++) { /* 256 = whole */
        int pan = p->pan[ch] == PAN_AUTO ? (ch == 0 ? -15 : 15) : p->pan[ch];
        if (sMono) { pan = 0; }
        gl[ch] = pan <= 0 ? 256 : (15 - pan) * 256 / 15;
        gr[ch] = pan >= 0 ? 256 : pan < -15 ? 0 : (15 + pan) * 256 / 15;
    }
    i = gl[0] + gl[1]; if (i > 256) { gl[0] = gl[0] * 256 / i; gl[1] = gl[1] * 256 / i; }
    i = gr[0] + gr[1]; if (i > 256) { gr[0] = gr[0] * 256 / i; gr[1] = gr[1] * 256 / i; }
    while (n + 32 <= ST_SAMPLES) {
        uint32_t end = p->loop ? p->loopEnd : p->total;
        const uint8_t *src;
        int16_t pcm[2][32];
        int count;
        if (p->pos >= end) {
            if (!p->loop) { break; }
            p->pos = p->loopStart & ~31u;
        }
        if (p->rd == p->wr) { break; }
        src = p->ring + p->rd % cap * p->group;
        for (ch = 0; ch < channels; ch++, src += FRAME) {
            int scale = (int)be16(src) + 1, h1 = p->hist[ch][0], h2 = p->hist[ch][1], c1 = p->c1, c2 = p->c2;
            for (i = 0; i < 32; i++) {
                int nib = (int)((uint32_t)src[2 + i / 2] << (i & 1 ? 28 : 24)) >> 28, s;
                s = clamp16(nib * scale + ((c1 * h1 + c2 * h2) >> 12));
                pcm[ch][i] = (int16_t)s;
                h2 = h1;
                h1 = s;
            }
            p->hist[ch][0] = h1;
            p->hist[ch][1] = h2;
        }
        p->rd++;
        count = end - p->pos < 32 ? (int)(end - p->pos) : 32;
        if (channels == 1) {
            memcpy(out + n, pcm[0], (size_t)count * 2);
        } else {
            for (i = 0; i < count; i++) {
                out[(n + i) * 2] = (int16_t)((pcm[0][i] * gl[0] + pcm[1][i] * gl[1]) >> 8);
                out[(n + i) * 2 + 1] = (int16_t)((pcm[0][i] * gr[0] + pcm[1][i] * gr[1]) >> 8);
            }
        }
        n += count;
        p->pos += 32;
    }
    return n;
}

static void stream_mix(Stream *p, int channel) {
    float mix[12] = {0}, v = p->vol <= -960 ? 0.0f : powf(10.0f, (float)p->vol / 200.0f);
    int pan = p->pan[0] == PAN_AUTO || sMono ? 0 : p->pan[0];
    p->mixed[0] = p->vol; p->mixed[1] = p->pan[0]; p->mixed[2] = sMono; p->mixed[3] = p->paused;
    ndspChnSetPaused(channel, p->paused);
    mix[0] = mix[1] = v;
    if (p->group == FRAME) { /* one channel: panned here */
        mix[0] = pan <= 0 ? v : v * (float)(15 - pan) / 15.0f;
        mix[1] = pan >= 0 ? v : pan < -15 ? 0.0f : v * (float)(15 + pan) / 15.0f;
    }
    ndspChnSetMix(channel, mix);
}

static void stream_run(Stream *p, int channel) {
    int i, playing = 0;

    if (p->stat != PLAYING || !p->ready) {
        return;
    }
    if (p->pos == 0 && p->rd == 0) { /* the first time */
        if (p->wr == 0) { return; }
        ndspChnReset(channel);
        ndspChnSetFormat(channel, p->group == FRAME ? NDSP_FORMAT_MONO_PCM16 : NDSP_FORMAT_STEREO_PCM16);
        ndspChnSetInterp(channel, NDSP_INTERP_POLYPHASE);
        ndspChnSetRate(channel, (float)p->rate);
        memset(p->wb, 0, sizeof(p->wb));
        p->slot = 0;
        stream_mix(p, channel);
    } else if (p->mixed[0] != p->vol || p->mixed[1] != p->pan[0] || p->mixed[2] != sMono || p->mixed[3] != p->paused) {
        stream_mix(p, channel);
    }
    for (i = 0; i < ST_BUFS && !busy(&p->wb[p->slot]); i++) {
        int16_t *pcm = p->pcm + p->slot * ST_SAMPLES * 2;
        int n = adx_decode(p, pcm);
        if (n == 0) { break; }
        give(channel, &p->wb[p->slot], pcm, n, (int)(p->group / FRAME));
        p->slot = (p->slot + 1) % ST_BUFS;
    }
    for (i = 0; i < ST_BUFS; i++) { playing |= busy(&p->wb[i]); }
    if (!playing) {
        if (!p->loop && p->pos >= p->total) { p->stat = PLAYEND; } else { gSound.gaps++; }
    }
    if (RING / p->group - (p->wr - p->rd) >= PIECE / p->group && (p->loop || p->next < end_group(p))) { LightEvent_Signal(&sRead); }
}

/* under sLock */
static void stream_stop(Stream *p) {
    ndspChnWaveBufClear((int)(p - sStream));
    if (p->own) { FSFILE_Close(p->handle); }
    p->own = 0;
    p->serial++;
    p->stat = STOP;
    p->ready = p->failed = p->loop = p->repeat = 0;
    p->pos = p->next = p->wr = p->rd = 0;
    memset(p->hist, 0, sizeof(p->hist));
}

static Stream *stream_of(void *p) { return p != NULL ? &sStream[(PortAdxView *)p - gPortAdxView] : NULL; }

void ADXT_Init(void) {}
void ADXT_SetReloadSct(void *p, int n) { (void)p; (void)n; }
void ADXT_SetSvrFreq(void *p, int n) { (void)p; (void)n; }
void *ADXT_Create(int channels, void *work, int size) {
    PortAdxView *v;
    (void)channels; (void)work; (void)size;
    if (gPortAdxCount >= STREAMS) { return NULL; }
    v = &gPortAdxView[gPortAdxCount];
    sStream[gPortAdxCount++].pan[0] = v->pan[0] = PAN_AUTO;
    stream_of(v)->pan[1] = v->pan[1] = PAN_AUTO;
    return v;
}

static void start(void *h, int part, int file, const char *name) {
    PortAdxView *v = h;
    Stream *p = stream_of(h);
    int n = 0;

    if (h == NULL) { return; }
    v->stat = PLAYING;
    v->left = SILENT_BLANKS;
    gPortAdxMusicMode[v - gPortAdxView] = 0;
    if (!sOn) { return; }
    LightLock_Lock(&sLock);
    stream_stop(p);
    p->part = part;
    p->file = file;
    for (; name != NULL && *name != '\0' && *name != ';' && n < (int)sizeof(p->name) - 1; name++) { p->name[n++] = *name == '\\' ? '/' : *name; }
    p->name[n] = '\0';
    p->stat = PLAYING;
    LightLock_Unlock(&sLock);
    LightEvent_Signal(&sRead);
}
void ADXT_StartAfs(void *p, int part, int file) { start(p, part, file, NULL); }
void ADXT_StartFname(void *p, char *name) { start(p, 0, 0, name); }
void ADXT_Stop(void *p) {
    if (p == NULL) { return; }
    ((PortAdxView *)p)->stat = STOP;
    if (sOn) {
        LightLock_Lock(&sLock);
        stream_stop(stream_of(p));
        LightLock_Unlock(&sLock);
    }
}
void ADXT_Pause(void *p, int on) { if (p != NULL) { ((PortAdxView *)p)->paused = stream_of(p)->paused = on != 0; } }
int ADXT_GetStat(void *p) { return p == NULL ? STOP : sOn ? stream_of(p)->stat : ((PortAdxView *)p)->stat; }
void ADXT_SetOutVol(void *p, int vol) { if (p != NULL) { ((PortAdxView *)p)->vol = stream_of(p)->vol = vol; } }
int ADXT_GetOutVol(void *p) { return p != NULL ? ((PortAdxView *)p)->vol : 0; }
void ADXT_SetOutPan(void *p, int ch, int pan) { if (p != NULL) { ((PortAdxView *)p)->pan[ch & 1] = stream_of(p)->pan[ch & 1] = pan; } }
void ADXT_SetOutputMono(int on) { sMono = on != 0; }
int func_00277A70(void *p) { (void)p; return 0; } /* movies ask whether the stream must be left alone: never */

/* The PC port lets songs without a loop of their own repeat too. */
static void repeat(void *h, int mode) {
    Stream *p = stream_of(h);
    if (h == NULL) { return; }
    gPortAdxMusicMode[(PortAdxView *)h - gPortAdxView] = mode;
    ((PortAdxView *)h)->left = -1;
    LightLock_Lock(&sLock);
    p->repeat = 1; /* (the header may not have been read yet) */
    if (p->ready && !p->failed && !p->loop && p->total >= 32) { p->loopStart = 0; p->loopEnd = p->total; p->loop = 1; }
    LightLock_Unlock(&sLock);
}
void Port_MusicRepeat(void *p) { repeat(p, 1); }
void Port_BattleMusicBegin(int random, unsigned unlocked) {
    gPortBattleMusicUnlocked = unlocked;
    repeat(&gPortAdxView[0], random ? 3 : 2);
}

/* -------------------------------------------------------------------------------------------------- voices */
static const uint8_t *chunk(const uint8_t *p, const char *name, uint32_t limit) { /* "SCEI<name>", stored backward */
    char tag[8] = {'I', 'E', 'C', 'S', name[3], name[2], name[1], name[0]};
    uint32_t o;
    for (o = 0; p != NULL && o + 16 <= limit; o += 4) {
        if (memcmp(p + o, tag, 8) == 0) { return p + o; }
    }
    return NULL;
}

/* Effect number -> where its sample starts, its rate. 0 = no such effect. */
static int lookup(const Bank *b, int id, uint32_t *start, uint32_t *rate) {
    const uint8_t *sesq = chunk(b->sq, "Sesq", 0x800), *setb = chunk(b->hd, "Setb", 0x1000), *vagi = chunk(b->hd, "Vagi", 0x1000);
    uint32_t timbre = (uint32_t)id, vag, o, size;

    if (vagi == NULL) { return 0; }
    if (sesq != NULL && 0x38u + 4u * timbre <= (size = le32(sesq + 8)) && (o = le32(sesq + 0x34 + 4 * timbre)) + 0x14 <= size && sesq[o + 0x11] == 0x90) {
        timbre = sesq[o + 0x13]; /* note on: 90, 00, timbre */
    }
    vag = setb != NULL && timbre <= setb[0x22] && 0x26u + timbre * setb[0x20] <= le32(setb + 8) ? le16(setb + 0x24 + timbre * setb[0x20]) : timbre;
    size = le32(vagi + 8);
    if (vag > le32(vagi + 0x0C) || 0x14u + 4u * vag > size || (o = le32(vagi + 0x10 + 4 * vag)) + 6 > size) { return 0; }
    *start = b->spu + le32(vagi + o);
    *rate = le16(vagi + o + 4);
    return *start + 16 <= SPU_SIZE && *rate != 0;
}

static int vag_decode(Voice *v, int16_t *out) {
    static const int f0[5] = {0, 60, 115, 98, 122}, f1[5] = {0, 0, -52, -55, -60};
    int n = 0, i, h1 = v->h1, h2 = v->h2;

    while (n + 28 <= SE_SAMPLES && !v->last && v->pos + 16 <= SPU_SIZE) {
        const uint8_t *p = sSpu + v->pos;
        int shift = p[0] & 15, filter = p[0] >> 4 & 7, flags = p[1], a, b;
        if (filter > 4) { filter = 0; }
        if (shift > 12) { shift = 9; }
        a = f0[filter]; b = f1[filter];
        if (flags & 4) { v->loopPos = v->pos; }
        for (i = 0; i < 28; i++) {
            int s = ((int)((uint32_t)p[2 + i / 2] << (i & 1 ? 24 : 28)) >> 28) * 4096 >> shift;
            s = clamp16(s + ((h1 * a + h2 * b + 32) >> 6));
            out[n++] = (int16_t)s;
            h2 = h1;
            h1 = s;
        }
        v->pos += 16;
        if (flags & 1) {
            if ((flags & 2) && v->loopPos != 0) { v->pos = v->loopPos; } else { v->last = 1; }
        }
    }
    v->h1 = h1;
    v->h2 = h2;
    return n;
}

static void voice_run(Voice *v, int channel) {
    float mix[12] = {0};
    int i, playing = 0, change = v->fresh || v->stopping, pause;

    if (!v->on) { return; }
    if (v->fresh) {
        v->fresh = 0;
        v->paused = 0;
        ndspChnReset(channel);
        ndspChnSetFormat(channel, NDSP_FORMAT_MONO_PCM16);
        ndspChnSetInterp(channel, NDSP_INTERP_POLYPHASE);
        ndspChnSetRate(channel, v->rate);
        memset(v->wb, 0, sizeof(v->wb));
        v->slot = 0;
    }
    if (v->stopping > 1) { /* silent since the last block: no click */
        ndspChnWaveBufClear(channel);
        v->on = 0;
        return;
    }
    if (v->stopping) { v->stopping = 2; } else { mix[0] = v->gl; mix[1] = v->gr; }
    if (change) { ndspChnSetMix(channel, mix); }
    pause = sBank[v->bank].paused && !v->stopping;
    if (pause != v->paused) { ndspChnSetPaused(channel, pause); v->paused = pause; }
    for (i = 0; i < SE_BUFS && !busy(&v->wb[v->slot]); i++) {
        int16_t *pcm = v->pcm + v->slot * SE_SAMPLES;
        int n = vag_decode(v, pcm);
        if (n == 0) { break; }
        give(channel, &v->wb[v->slot], pcm, n, 1);
        v->slot = (v->slot + 1) % SE_BUFS;
    }
    for (i = 0; i < SE_BUFS; i++) { playing |= busy(&v->wb[i]); }
    if (!playing) { v->on = 0; }
}

static void player_main(void *unused) {
    int i;
    (void)unused;
    while (!sQuit) {
        u64 t;
        LightEvent_Wait(&sWake);
        LightLock_Lock(&sLock);
        t = svcGetSystemTick();
        for (i = 0; i < STREAMS; i++) { stream_run(&sStream[i], i); }
        for (i = 0; i < VOICES; i++) { voice_run(&sVoice[i], STREAMS + i); }
        gSound.ticks += svcGetSystemTick() - t;
        LightLock_Unlock(&sLock);
    }
}

static int slot_of(int mask) {
    int i;
    for (i = 0; i < BANKS; i++) {
        if (mask & 1 << i) { return i; }
    }
    return -1;
}

/* The commands below run under sLock. */
static void play(int mask, int id, int volume, int pan, int pitch, int handle) {
    int slot = slot_of(mask), k, pick = -1;
    uint32_t start, rate;
    float theta, gain;
    Voice *v;

    if (slot < 0 || !sBank[slot].set || !lookup(&sBank[slot], id, &start, &rate)) { return; }
    for (k = 0; k < VOICES; k++) {
        if (slot >= 4 && sVoice[k].on && sVoice[k].bank == slot && !sVoice[k].stopping) { sVoice[k].stopping = 1; } /* a fighter has one mouth */
        if (!sVoice[k].on && pick < 0) { pick = k; }
    }
    if (pick < 0) { /* all busy: one that is ending, else the oldest */
        for (pick = 0, k = 1; k < VOICES; k++) {
            if (sVoice[k].stopping != 0 ? sVoice[pick].stopping == 0 : sVoice[pick].stopping == 0 && (int)(sVoice[k].serial - sVoice[pick].serial) < 0) { pick = k; }
        }
        gSound.stolen++;
    }
    v = &sVoice[pick];
    v->bank = slot;
    v->id = id;
    v->handle = handle;
    v->pos = start;
    v->loopPos = 0;
    v->h1 = v->h2 = v->last = v->stopping = 0;
    v->rate = (float)rate * powf(2.0f, (float)pitch / 1200.0f);
    theta = (sMono ? 0.5f : (float)pan / 127.0f) * (float)M_PI_2;
    gain = (float)volume / 127.0f * sBank[slot].volume * SE_GAIN * (float)M_SQRT2;
    v->gl = cosf(theta) * gain;
    v->gr = sinf(theta) * gain;
    v->serial = ++sSerial;
    v->fresh = v->on = 1;
    gSound.effects++;
    if (gSound.verbose) { fprintf(stderr, "3ds: sound: bank %d effect %d: %lu Hz, volume %d, pan %d, pitch %d\n", slot, id, rate, volume, pan, pitch); }
}

/* by bank and number (id < 0: any), or by handle */
static void stop(int mask, int id, int handle) {
    int k;
    for (k = 0; k < VOICES; k++) {
        Voice *v = &sVoice[k];
        if (v->on && !v->stopping && (handle >= 0 ? v->handle == handle : (mask & 1 << v->bank) && (id < 0 || v->id == id))) { v->stopping = 1; }
    }
}

/* sceSdRemote: 0x80D0 copies a bank's samples to the sound chip's memory, 0x80F0 asks whether that is over: always. */
int func_002967C0(int block, int cmd, int core, int mode, void *from, uint32_t to, uint32_t size) {
    (void)block; (void)core; (void)mode;
    if (cmd == 0x80D0 && sSpu != NULL && from != NULL) {
        if (to < SPU_SIZE && size <= SPU_SIZE - to) { memcpy(sSpu + to, from, size); }
        else { fprintf(stderr, "3ds: sound: %lu bytes do not fit in the sound memory at %lx\n", size, to); }
    }
    return cmd == 0x80F0;
}

/* The game's sound program on the PS2's second processor (SOUNDS.IRX): one command, answered at once. */
int sceSifCallRpc(void *client, int cmd, int mode, void *send, int sendSize, void *recv, int recvSize, void *cb, void *arg) {
    const int32_t *w = send;
    const uint8_t *c = (const uint8_t *)send + 4;
    int i;

    (void)client; (void)mode; (void)cb; (void)arg;
    if (recv != NULL && recvSize >= 4) { memset(recv, 0, 4); }
    if (!sOn) { return 0; }
    LightLock_Lock(&sLock);
    switch (cmd) {
    case 0x0: case 0x2: stop(-1, -1, -1); break;            /* start, reset */
    case 0x3:                                                /* a bank: samples, header table, sequence table */
        if ((i = slot_of(w[0])) >= 0) {
            sBank[i] = (Bank){1, 0, (uint32_t)w[1], (const uint8_t *)w[2], (const uint8_t *)w[3], sBank[i].volume != 0.0f ? sBank[i].volume : 1.0f};
        }
        break;
    case 0x4:
        stop(w[0], -1, -1);
        for (i = 0; i < BANKS; i++) { if (w[0] & 1 << i) { sBank[i].set = 0; } }
        break;
    case 0x5: sMono = w[0] != 0; break;
    case 0x6: for (i = 0; i < BANKS; i++) { if (w[0] & 1 << i) { sBank[i].paused = w[1] != 0; } } break;
    case 0x7: for (i = 0; i < BANKS; i++) { if (w[0] & 1 << i) { sBank[i].volume = (float)w[1] / 127.0f; } } break;
    case 0xA: stop(w[0], -1, -1); break;
    case 0xD:                                                /* a frame's queue: type, loop, handle, bank, id, volume, pan, pitch */
        for (i = 0; i < w[0] && i < (sendSize - 4) / 12; i++, c += 12) {
            if (c[0] == 0) { play(1 << c[4], c[5], c[6], c[7], (int32_t)le32(c + 8), (int)le16(c + 2)); }
            else if (c[0] == 1) { stop(1 << c[4], c[5], -1); }
            else if (c[0] == 2) { stop(0, -1, (int)le16(c + 2)); }
        }
        break;
    default: break; /* 9, once a frame, and what the game never sends */
    }
    LightLock_Unlock(&sLock);
    if (cmd == 0xD) { LightEvent_Signal(&sWake); }
    return 0;
}

typedef struct { uint32_t data, addr; int32_t size, mode; } SifDma;
uint32_t sceSifSetDma(SifDma *d, int count) { /* main memory -> the second processor's: here both are the same */
    for (; count > 0; count--, d++) {
        if (d->addr != 0 && d->data != 0 && d->size > 0) { memcpy((void *)d->addr, (void *)d->data, (size_t)d->size); }
    }
    return 1;
}

/* ------------------------------------------------------------------------------------------------- the mixer */
static void block_done(void *unused) { (void)unused; LightEvent_Signal(&sWake); }

int Sound_Init(void) {
    int own = access("sdmc:/3ds/dspfirm.cdc", F_OK) == 0;
    Result r;
    int16_t *pcm;
    uint8_t *ring;
    int i;

    LightLock_Init(&sLock);
    if (!own) { ndspUseComponent(kOpenDsp, (u32)(kOpenDspEnd - kOpenDsp), 0xFF, 0xFF); }
    r = ndspInit();
    fprintf(stderr, "3ds: sound: %s, %08lx\n", own ? "the console's own mixer" : "OpenDSP", r);
    if (R_FAILED(r)) {
        fprintf(stderr, "3ds: sound: no mixer (%08lx)\n", r);
        return 0;
    }
    pcm = linearAlloc((STREAMS * ST_BUFS * ST_SAMPLES * 2 + VOICES * SE_BUFS * SE_SAMPLES) * 2);
    ring = malloc(STREAMS * RING);
    sSpu = calloc(1, SPU_SIZE);
    if (pcm == NULL || ring == NULL || sSpu == NULL) {
        fprintf(stderr, "3ds: sound: no memory\n");
        ndspExit();
        return 0;
    }
    for (i = 0; i < STREAMS; i++, pcm += ST_BUFS * ST_SAMPLES * 2) { sStream[i].pcm = pcm; sStream[i].ring = ring + i * RING; }
    for (i = 0; i < VOICES; i++, pcm += SE_BUFS * SE_SAMPLES) { sVoice[i].pcm = pcm; }
    LightEvent_Init(&sWake, RESET_ONESHOT);
    LightEvent_Init(&sRead, RESET_ONESHOT);
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspSetCallback(block_done, NULL);
    sPlayer = threadCreate(player_main, NULL, 16 * 1024, 0x20, 0, false);
    sReader = threadCreate(reader_main, NULL, 16 * 1024, 0x21, 0, false);
    sOn = sPlayer != NULL && sReader != NULL;
    return sOn;
}

void Sound_Exit(void) {
    if (!sOn) { return; }
    sOn = 0;
    sQuit = 1;
    LightEvent_Signal(&sWake);
    LightEvent_Signal(&sRead);
    threadJoin(sPlayer, 1000000000);
    threadJoin(sReader, 1000000000);
    ndspExit();
}
