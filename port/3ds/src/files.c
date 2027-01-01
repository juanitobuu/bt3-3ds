/* The disc's files on the SD card, as they are on the disc: DATA_ROOT/disc/DATA/PZS3US0.AFS (1, 2), DATA_ROOT/disc/...
   The archives are larger than 2 GB can be, so they are read through the file system service, which takes 64-bit
   offsets, and not through the C library. Interface: port/src/plat_file.c. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "n3ds.h"

typedef struct { Handle file; uint32_t *toc, count; int tried; } Archive; /* toc: offset, size of each entry */
static Archive sArchive[3];

static Result open_sd(Handle *file, const char *path) { /* path: from the card's root */
    return FSUSER_OpenFileDirectly(file, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""), fsMakePath(PATH_ASCII, path), FS_OPEN_READ, 0);
}

static uint32_t read_at(Handle file, uint64_t offset, void *buf, uint32_t size) {
    uint32_t got = 0;
    return R_SUCCEEDED(FSFILE_Read(file, &got, offset, buf, size)) ? got : 0;
}

static Archive *archive(int n) {
    Archive *a = &sArchive[n];
    char path[64];
    uint32_t head[2];

    if (!a->tried) {
        a->tried = 1;
        snprintf(path, sizeof(path), "/3ds/bt3/disc/DATA/PZS3US%d.AFS", n);
        if (R_SUCCEEDED(open_sd(&a->file, path))) {
            if (read_at(a->file, 0, head, 8) == 8 && memcmp(head, "AFS", 4) == 0 && head[1] < 0x10000) {
                a->toc = malloc(head[1] * 8);
                if (a->toc != NULL && read_at(a->file, 8, a->toc, head[1] * 8) == head[1] * 8) {
                    a->count = head[1];
                }
            }
            fprintf(stderr, "3ds: PZS3US%d.AFS: %lu archivos\n", n, (unsigned long)a->count);
        }
    }
    return a;
}

int Files_Probe(void) {
    int n, found = 0;
    for (n = 0; n < 3; n++) {
        found += archive(n)->count != 0;
    }
    return found;
}

/* "pzs3us1/00042.bin" -> the archive and the entry; NULL: not a file of an archive */
static Archive *entry(const char *rel, uint32_t *index) {
    Archive *a;
    if (strncmp(rel, "pzs3us", 6) != 0 || rel[6] < '0' || rel[6] > '2' || rel[7] != '/') {
        return NULL;
    }
    a = archive(rel[6] - '0');
    *index = strtoul(rel + 8, NULL, 10);
    return *index < a->count ? a : NULL;
}

/* For the sound's reader, which reads while the game does: a file's place, on a handle of its own (own: close it after). */
int Files_Stream(const char *rel, Handle *file, u64 *base, uint32_t *size, int *own) {
    static Handle stream[3];
    char path[192];
    uint64_t length;
    uint32_t i;
    Archive *a = entry(rel, &i);

    if (a != NULL) {
        *file = stream[a - sArchive];
        snprintf(path, sizeof(path), "/3ds/bt3/disc/DATA/PZS3US%d.AFS", (int)(a - sArchive));
        if (*file == 0 && R_FAILED(open_sd(file, path))) { return 0; }
        stream[a - sArchive] = *file;
        *base = a->toc[i * 2];
        *size = a->toc[i * 2 + 1];
        *own = 0;
        return *size != 0;
    }
    snprintf(path, sizeof(path), "/3ds/bt3/%s", rel);
    if (strncmp(rel, "disc/", 5) != 0 || R_FAILED(open_sd(file, path))) { return 0; }
    if (R_FAILED(FSFILE_GetSize(*file, &length))) { FSFILE_Close(*file); return 0; }
    *base = 0;
    *size = (uint32_t)length;
    *own = 1;
    return 1;
}

/* the loose file read last stays open: the game reads one in many small pieces */
static char sLooseName[128];
static Handle sLoose;
static uint64_t sLooseSize;

static int loose(const char *rel) {
    char path[192];
    if (sLooseName[0] != '\0' && strcmp(rel, sLooseName) == 0) {
        return 1;
    }
    if (sLooseName[0] != '\0') {
        FSFILE_Close(sLoose);
        sLooseName[0] = '\0';
    }
    snprintf(path, sizeof(path), "/3ds/bt3/%s", rel);
    if (strlen(rel) >= sizeof(sLooseName) || R_FAILED(open_sd(&sLoose, path))) {
        return 0;
    }
    if (R_FAILED(FSFILE_GetSize(sLoose, &sLooseSize))) {
        FSFILE_Close(sLoose);
        return 0;
    }
    strcpy(sLooseName, rel);
    return 1;
}

long Port_FileSize(const char *rel) {
    uint32_t i;
    Archive *a = entry(rel, &i);
    if (a != NULL) {
        return (long)a->toc[i * 2 + 1];
    }
    if (loose(rel)) {
        return (long)sLooseSize;
    }
    fprintf(stderr, "3ds: no existe %s\n", rel);
    return -1;
}

/* In a fight the game asks for what comes next (a transformation, a technique) and goes on while the disc turns, looking now
   and then whether it is there. So it is here: a thread reads it, and the picture does not stop for the card. Outside a
   fight, where the game waits for everything, it is read at once. (link.py puts the four functions below in the place of
   plat_file.c's, which reads at once always.) */
FileCounts gFiles;
static struct { Handle file; uint64_t offset; void *buf; uint32_t size; const void *who; } sJob;
static volatile int sReading;   /* the thread has a read to do, or does it */
static int sLater;              /* ADXF_ReadNw is asking: it may be left to the thread */
static LightEvent sGo, sRead;
static Thread sReader;
extern int Port_BattleSeqState(void); /* headless.c: 3 = the fight is on */
extern int __real_ADXF_ReadNw(void *h, int nsct, void *buf), __real_ADXF_GetStat(void *h), __real_ADXF_Stop(void *h);
extern void __real_ADXF_Close(void *h);

static void reader(void *arg) {
    (void)arg;
    for (;;) {
        uint32_t got;
        LightEvent_Wait(&sGo);
        if (!sReading) { continue; }
        got = read_at(sJob.file, sJob.offset, sJob.buf, sJob.size);
        if (got < sJob.size) { memset((uint8_t *)sJob.buf + got, 0, sJob.size - got); }
        __dmb();
        sReading = 0;
        LightEvent_Signal(&sRead);
    }
}
static void read_wait(void) {
    u64 t = svcGetSystemTick();
    if (!sReading) { return; }
    while (sReading) { LightEvent_Wait(&sRead); }
    gFiles.ticks += svcGetSystemTick() - t;
}
int __wrap_ADXF_ReadNw(void *h, int nsct, void *buf) {
    int n;
    read_wait();
    sJob.who = h;
    sLater = Port_BattleSeqState() == 3;
    n = __real_ADXF_ReadNw(h, nsct, buf);
    sLater = 0;
    return n;
}
int __wrap_ADXF_GetStat(void *h) { return sReading && sJob.who == h ? 2 : __real_ADXF_GetStat(h); } /* (2: still reading) */
int __wrap_ADXF_Stop(void *h) { if (sJob.who == h) { read_wait(); } return __real_ADXF_Stop(h); }
void __wrap_ADXF_Close(void *h) { if (sJob.who == h) { read_wait(); } __real_ADXF_Close(h); }
void __wrap_ADXM_ExecMain(void) { if (sReading) { svcSleepThread(100000); } } /* (called while it waits for a file) */

size_t Port_FileReadAt(const char *rel, long offset, void *buf, size_t bytes) {
    u64 t;
    uint32_t i;
    Archive *a = entry(rel, &i);
    uint64_t base = a != NULL ? a->toc[i * 2] : 0, size;

    if (a == NULL && !loose(rel)) {
        return 0;
    }
    size = a != NULL ? a->toc[i * 2 + 1] : sLooseSize;
    if (offset < 0 || (uint64_t)offset >= size) {
        return 0;
    }
    if (bytes > size - (uint64_t)offset) { /* in an archive the next file follows */
        bytes = (size_t)(size - (uint64_t)offset);
    }
    gFiles.reads++; gFiles.bytes += bytes;
    if (a != NULL && sLater && bytes != 0) {
        if (sReader == NULL) {
            LightEvent_Init(&sGo, RESET_ONESHOT); LightEvent_Init(&sRead, RESET_ONESHOT);
            sReader = threadCreate(reader, NULL, 8 * 1024, 0x22, 0, true);
        }
        if (sReader != NULL) {
            sJob.file = a->file; sJob.offset = base + (uint64_t)offset; sJob.buf = buf; sJob.size = bytes;
            __dmb();
            sReading = 1;
            LightEvent_Signal(&sGo);
            gFiles.later++;
            return bytes;
        }
    }
    t = svcGetSystemTick();
    bytes = read_at(a != NULL ? a->file : sLoose, base + (uint64_t)offset, buf, bytes);
    gFiles.ticks += svcGetSystemTick() - t;
    return bytes;
}

int Port_FcacheReadStart(const char *rel, void *buf, int cap) { (void)rel; (void)buf; (void)cap; return 0; } /* 0: read it in the frame */

/* ------------------------------------------------------------------------------------------- the data tables
   The program carries the shape of the game's tables, not their values: those are copied from the user's own
   SLUS_216.78 (an ELF; source 0, as one image from 0x100000) and BIN/DBZP.BIN (source 1) at start. */
#define IMAGE_BASE 0x100000u
#define IMAGE_SIZE (0x2FF180u - IMAGE_BASE)

int Tables_Load(const char **error) {
    static const char kElf[] = "disc/SLUS_216.78", kMenu[] = "disc/BIN/DBZP.BIN";
    uint8_t head[0x34], *src[2] = {NULL, NULL};
    uint32_t size[2] = {IMAGE_SIZE, 0}, shoff, i, k, sh[6];
    uint16_t entSize, count;
    uint64_t hash = 0xCBF29CE484222325ull;
    int ok = 0;

    *error = "falta " DATA_ROOT "/disc/SLUS_216.78";
    if (Port_FileReadAt(kElf, 0, head, sizeof(head)) != sizeof(head) || memcmp(head, "\177ELF", 4) != 0) {
        return 0;
    }
    memcpy(&shoff, head + 0x20, 4);
    memcpy(&entSize, head + 0x2E, 2);
    memcpy(&count, head + 0x30, 2);
    src[0] = calloc(1, IMAGE_SIZE);
    *error = "memoria insuficiente para las tablas";
    if (src[0] == NULL) {
        return 0;
    }
    for (i = 0; i < count; i++) { /* sections: name, type, flags, address, offset, size */
        if (Port_FileReadAt(kElf, (long)(shoff + i * entSize), sh, sizeof(sh)) == sizeof(sh) && (sh[2] & 2) && sh[1] != 8 &&
            sh[5] != 0 && sh[3] >= IMAGE_BASE && sh[5] <= IMAGE_SIZE && sh[3] - IMAGE_BASE <= IMAGE_SIZE - sh[5]) {
            Port_FileReadAt(kElf, (long)sh[4], src[0] + (sh[3] - IMAGE_BASE), sh[5]);
        }
    }
    *error = "falta " DATA_ROOT "/disc/BIN/DBZP.BIN";
    if (Port_FileSize(kMenu) > 0) {
        size[1] = (uint32_t)Port_FileSize(kMenu);
        src[1] = malloc(size[1]);
        if (src[1] != NULL && Port_FileReadAt(kMenu, 0, src[1], size[1]) == size[1]) {
            *error = "el disco no es la version USA original (SLUS-21678)";
            for (i = 0; i < gTableRunCount; i++) {
                const TableRun *r = &gTableRuns[i];
                if (r->source > 1 || r->offset > size[r->source] || r->size > size[r->source] - r->offset) {
                    break;
                }
                memcpy(r->to, src[r->source] + r->offset, r->size);
                for (k = 0; k < r->size; k++) {
                    hash = (hash ^ src[r->source][r->offset + k]) * 0x100000001B3ull;
                }
            }
            ok = i == gTableRunCount && hash == gTableChecksum;
        }
    }
    free(src[0]);
    free(src[1]);
    return ok;
}

/* ------------------------------------------------------------------------------------------- what a disc may lack */
/* A technique that throws a thing has its model in the fighter's file. A fighter's file may have such a
   technique and no model for it: what lies in its place is the next part of the file, whose numbers were taken for
   addresses, and the program ended there. Without a model there is no thing, as when the game has no object left for one
   (-1): the technique itself goes on. A model begins with the number of its parts and where each of them is, one behind the
   other. */
extern int __real_EftObj_Create(void *res, void *model);
int __wrap_EftObj_Create(void *res, void *model) {
    const u32 *w = model;
    MemInfo about;
    PageInfo page;
    int i, ok = ((u32)model & 3) == 0 && R_SUCCEEDED(svcQueryMemory(&about, &page, (u32)model)) && (about.perm & MEMPERM_READ) &&
                about.base_addr + about.size - (u32)model >= 20;
    if (ok) { ok = w[0] != 0 && w[0] <= 0x400 && w[1] >= 8; }
    for (i = 1; ok && i < 5; i++) { ok = w[i] < 0x1000000 && (i == 1 || w[i] >= w[i - 1]); }
    if (ok) { return __real_EftObj_Create(res, model); }
    {
        static int told;
        if (told++ < 20) { fprintf(stderr, "3ds: a technique's model is not one (%p): left out\n", model); }
    }
    return -1;
}
