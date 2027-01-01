/*
 * Nintendo 3DS start-up: checks what the game needs, copies its data tables from the user's disc files and
 * enters the game: its own menus, with the picture on the top screen (video.c), the controls (input.c) and the sound
 * (sound.c). With combate.txt on the card it goes straight to a CPU against CPU fight instead, and measures it.
 * The bottom screen shows the controls (panel.c); the frame's times go to log.txt.
 */
#include <3ds.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "n3ds.h"
#include "gs3.h"

/* libctru splits the application's memory between the C heap and the linear heap (what the GPU can read). */
u32 __ctru_linear_heap_size = 92 * 1024 * 1024; /* the game's heap is in it (memory.c), and the textures */
u32 __stacksize__ = 1024 * 1024; /* the game's own main() runs on this stack */


extern int Game_EntryMain(void); /* the game's main(), renamed by build_game.py */
extern void __real_exit(int code) __attribute__((noreturn));
extern int Port_ButtonsForMenu(void); /* neutral.c */
extern int Port_BattleSeqState(void); /* headless.c: 3 = the fight is on, -1 = outside a battle */

static void wait_start(void) {
    printf("\nSTART: salir\n");
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) {
            break;
        }
        gspWaitForVBlank();
    }
}

static void log_end(void);
static void quit(int code) {
    Video_Off();
    fflush(NULL);
    log_end();
    Sound_Exit();
    osSetSpeedupEnable(false);
    gfxExit();
    __real_exit(code);
}

void Fatal(const char *what, const char *detail) {
    Panel_Off();
    printf("\n\x1b[31m%s\x1b[0m\n%s\n", what, detail);
    fprintf(stderr, "3ds: FATAL: %s: %s\n", what, detail);
    fflush(NULL);
    wait_start();
    quit(1);
    for (;;) {
    }
}

/* A function the port does not have yet was reached (the stubs of link.py). */
void Missing(const char *name) { Fatal("Falta implementar", name); }

/* ------------------------------------------------------------------------------------------------- timing */
#define BLANK_TICKS 4481136 /* between two of the screen's */
static u64 sLast, sSum, sWorst;
static struct { u64 waited, files; unsigned reads, kb; } sWorstWas; /* what the worst blank spent waiting for the picture and the card */
static unsigned sBlanks, sAll;
static u64 sTotal;           /* the whole fight */
static unsigned sOver;       /* its blanks that took longer than half a frame of 33.4 ms */

extern int BtlCharApi_GetHp(int objId);
extern char *BtlChar_FindBySide(int side); /* +0x10: its position, x y z */
extern unsigned Heap_LowestFree(void);

/* The log is written by a thread: what the game says goes to a ring, and from there to the card at once, so that a crash does
   not take the last lines with it. (The game's own thread used to write it: eleven lines every two seconds of a fight, for
   which the card takes up to six hundredths of a second, and the picture stood still.) */
#define LOG_RING 32768
static char sLog[LOG_RING];
static volatile uint32_t sLogPut, sLogGot, sLogOnCard;
static LightEvent sLogGo;
static _ssize_t (*sLogWrite)(struct _reent *, void *, const char *, size_t);
static _ssize_t log_put(struct _reent *r, void *cookie, const char *text, size_t size) { /* (a stream is one thread's at a time) */
    int i, k, n = (int)size;
    (void)r; (void)cookie;
    for (i = 0; i < n; i += k) {
        uint32_t room;
        while ((room = LOG_RING - (sLogPut - sLogOnCard)) == 0) { LightEvent_Signal(&sLogGo); svcSleepThread(1000000); }
        k = n - i < (int)room ? n - i : (int)room;
        if (k > (int)(LOG_RING - sLogPut % LOG_RING)) { k = (int)(LOG_RING - sLogPut % LOG_RING); }
        memcpy(sLog + sLogPut % LOG_RING, text + i, (size_t)k);
        __dmb();
        sLogPut += (uint32_t)k;
    }
    LightEvent_Signal(&sLogGo);
    return n;
}
static void log_main(void *arg) {
    (void)arg;
    for (;;) {
        LightEvent_Wait(&sLogGo);
        svcSleepThread(2000000); /* (the lines that come with it) */
        while (sLogPut != sLogGot) {
            uint32_t n = sLogPut - sLogGot, at = sLogGot % LOG_RING;
            __dmb();
            if (n > LOG_RING - at) { n = LOG_RING - at; }
            sLogWrite(_REENT, stderr->_cookie, sLog + at, n);
            sLogGot += n;
        }
        fsync(fileno(stderr));
        sLogOnCard = sLogGot;
    }
}
static void log_begin(void) {
    LightEvent_Init(&sLogGo, RESET_ONESHOT);
    sLogWrite = stderr->_write;
    if (threadCreate(log_main, NULL, 16 * 1024, 0x2E, 0, true) != NULL) { stderr->_write = log_put; }
}
static void log_keep(void) { fflush(stderr); }
static void log_end(void) { /* before the program goes */
    int i;
    fflush(stderr);
    for (i = 0; i < 2000 && sLogOnCard != sLogPut && stderr->_write == log_put; i++) { LightEvent_Signal(&sLogGo); svcSleepThread(1000000); }
}

/* The same sum on every machine, to compare an emulator's figures with a console's. */
static void calibrate(void) {
    extern void Mtx_Mul(float *out, const float *a, const float *b);
    static float a[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, b[16];
    u64 t = svcGetSystemTick();
    int i;
    for (i = 0; i < 100000; i++) {
        Mtx_Mul(b, a, a);
    }
    t = svcGetSystemTick() - t;
    fprintf(stderr, "3ds: calibration: Mtx_Mul %.3f us\n", (double)t / 100000 / (SYSCLOCK_ARM11 / 1e6));
}

void Frame_Report(void) {
    double ms = sBlanks != 0 ? (double)sSum / sBlanks / (SYSCLOCK_ARM11 / 1000.0) : 0.0;
    /* a fight's frame lasts two blanks: 33.4 ms */
    fprintf(stderr, "3ds: blanks %u: %.2f ms per frame of two blanks, worst blank %.2f ms (waiting for the picture %.1f, for the card %.1f: %u reads, %u KB), C heap used %u KB, linear free %u KB\n", sAll, ms * 2.0,
            (double)sWorst / (SYSCLOCK_ARM11 / 1000.0), (double)sWorstWas.waited / (SYSCLOCK_ARM11 / 1000.0), (double)sWorstWas.files / (SYSCLOCK_ARM11 / 1000.0), sWorstWas.reads, sWorstWas.kb, (unsigned)(mallinfo().uordblks >> 10), (unsigned)(linearSpaceFree() >> 10));
    if (gVideo.frames != 0) {
        VideoTimes v = gVideo;
        double k = 1.0 / v.frames / (SYSCLOCK_ARM11 / 1000.0);
        static u64 then;
        static unsigned shown;
        u64 now = svcGetSystemTick();
        unsigned i, all = 0;
        fprintf(stderr, "3ds:   picture (core %d): list %.2f ms (textures %.2f), hand-over %.2f, waited for the chip %.2f, chip drawing %.2f; worst list %.2f; the game waited %.2f; halfway pictures %u of %u (%u made while the chip read the one before, %u left out at a cut), shown %.1f a second\n",
                v.core, (double)v.list * k, (double)v.tex * k, (double)v.flush * k, (double)v.wait * k, v.gpuMs / v.frames, (double)v.worst / (SYSCLOCK_ARM11 / 1000.0), (double)v.gameWait * k, v.halfway, v.frames, v.early, v.cuts, (double)(v.shown - shown) * SYSCLOCK_ARM11 / (double)(now - then));
        then = now; shown = v.shown;
        fprintf(stderr, "3ds:   last list: %u draws (%u + %u cuts), %u strips of %u vertices (%u more outside), %u triangles, %u skipped; %u batches %u regs %u uploads (%u KB, written %u KB), copied %u qw, unknown %u, interpreted %u; textures %u, %u KB, new %u; commands %.0f%%\n",
                v.draws, v.far, v.step, v.strips, gList.stripVerts, v.outside, v.prims, v.skipped, gList.batches, gList.regs, gList.uploads, gList.uploadBytes >> 10, gList.writtenBytes >> 10, gList.copied,
                gList.unknown, gList.interpreted, v.textures, v.texKb, v.newTex, v.cmd * 100.0f);
        fprintf(stderr, "3ds:   pictures that stayed too long %u, the longest %u blanks; the game waited %.2f ms for what it sent outside a list\n", v.late, v.longest, (double)v.sendWait * k);
        fprintf(stderr, "3ds:   the worst list had %u new textures (%.2f ms; %u made small for now, %u in all), %u uploads, %u KB written; %d pictures a second chosen\n", v.worstWas.tex, (double)v.worstWas.texTicks / (SYSCLOCK_ARM11 / 1000.0), v.worstWas.small, v.small, v.worstWas.uploads, v.worstWas.kb, gSixty ? 60 : 30);
        {
            static FileCounts was;
            FileCounts f = gFiles;
            fprintf(stderr, "3ds:   card: %u reads (%u of them while the game went on), %u KB; the game waited %.1f ms for them\n", f.reads - was.reads, f.later - was.later, (f.bytes - was.bytes) >> 10, (double)(f.ticks - was.ticks) / (SYSCLOCK_ARM11 / 1000.0));
            was = f;
        }
        v.list = v.flush = v.wait = v.tex = v.gameWait = v.sendWait = v.worst = 0; v.late = v.longest = v.small = 0; v.gpuMs = 0; v.halfway = v.early = v.cuts = 0;
        for (i = 0; i < 8; i++) { all += v.hot[i]; }
        if (all != 0) {
            fprintf(stderr, "3ds:   the chip: vertex reading %u%%, vertex program %u%%, triangles %u%%, pixels %u%%, texture reading %u%%, lighting %u%%, combining %u%%, the picture's memory %u%% (of %u)\n",
                    v.hot[0] * 100 / all, v.hot[1] * 100 / all, v.hot[2] * 100 / all, v.hot[3] * 100 / all, v.hot[4] * 100 / all, v.hot[5] * 100 / all, v.hot[6] * 100 / all, v.hot[7] * 100 / all, all);
        }
        fprintf(stderr, "3ds:   a picture takes the chip %.2f ms, a halfway one %.2f; with its fighters in the main memory %.2f, in its own %.2f; models as strips %.2f, as triangles %.2f; models kept %u, %u vertices\n", v.picMs, v.halfMs, v.tryMs[0][0], v.tryMs[0][1], v.tryMs[1][0], v.tryMs[1][1], v.kept, v.keptVerts);
        memset(v.hot, 0, sizeof(v.hot)); v.hotAsked = 1;
        v.frames = v.newTex = 0;
        gVideo = v;
    }
    fprintf(stderr, "3ds:   sound: %u streams, %u effects (%u cut another), %u gaps, %.3f ms per blank\n", gSound.streams, gSound.effects, gSound.stolen, gSound.gaps,
            sBlanks != 0 ? (double)gSound.ticks / sBlanks / (SYSCLOCK_ARM11 / 1000.0) : 0.0);
    gSound.streams = gSound.effects = gSound.stolen = gSound.gaps = 0;
    gSound.ticks = 0;
    if (Port_BattleSeqState() == 3) { /* (to see that it is a fight: they move, and lose health) */
        char *a = BtlChar_FindBySide(0), *b = BtlChar_FindBySide(1);
        if (a != NULL && b != NULL) {
            float *p = (float *)(a + 0x10), *q = (float *)(b + 0x10);
            fprintf(stderr, "3ds:   health %d %d, at %.0f %.0f %.0f and %.0f %.0f %.0f\n", BtlCharApi_GetHp(0), BtlCharApi_GetHp(1),
                    p[0], p[1], p[2], q[0], q[1], q[2]);
        }
    }
    sSum = sWorst = 0;
    sBlanks = 0;
    log_keep();
}

/* A thread above all others looks twice a second whether the chip and the game go on. If the chip owes something for four
   seconds, or the game has not come to a blank in thirty, what they were at goes to the log and to hang.bin, and the lower
   screen says so: a picture that stands still says nothing. */
static volatile unsigned sBeat;
static char *sMainStack;
static void watch_main(void *arg) {
    unsigned done = 0, beat = 0, d;
    int still = 0, quiet = 0, busy, told = 0;
    (void)arg;
    for (;;) {
        svcSleepThread(500000000ll);
        d = Video_Progress(&busy);
        if (!aptIsActive() || !busy || d != done) { still = 0; } else { still++; }
        if (!aptIsActive() || beat != sBeat) { quiet = 0; } else { quiet++; }
        done = d; beat = sBeat;
        if (still == 8 || (quiet == 60 && !told)) {
            FILE *bin = fopen(DATA_ROOT "/hang.bin", "wb");
            told = 1;
            fprintf(stderr, "3ds: STOPPED: %s, blank %u of the fight, beat %u\n", still == 8 ? "the chip" : "the game", sAll, sBeat);
            Video_Stopped(stderr, NULL);
            log_keep();
            if (bin != NULL) {
                Video_Stopped(stderr, bin);
                fwrite(sMainStack - 24 * 1024, 1, 24 * 1024, bin);
                fclose(bin);
            }
            if (still == 8) {
                Panel_Off();
                printf("\n\x1b[31mEl chip grafico se ha parado\x1b[0m\nQueda anotado en log.txt y hang.bin\n(sdmc:/3ds/bt3).\n\nManten pulsado POWER para apagar.\n");
                for (;;) { svcSleepThread(1000000000ll); }
            }
        }
    }
}
static void Watch_Start(void) {
    sMainStack = __builtin_frame_address(0);
    threadCreate(watch_main, NULL, 16 * 1024, 0x19, 0, true);
}

/* The fight's average, when it ends and when the program does. */
static void result(void) {
    double ms;
    if (sAll == 0) { return; }
    if (sBlanks != 0) { Frame_Report(); }
    ms = (double)sTotal / sAll / (SYSCLOCK_ARM11 / 1000.0) * 2.0;
    fprintf(stderr, "3ds: RESULT: %.2f ms per frame over %u blanks (limit 33.4), %u blanks over 16.7 ms, least free heap %u KB\n", ms, sAll,
            sOver, Heap_LowestFree() >> 10);
    log_keep();
}

/* Called once per vertical blank by plat_stub.c (the PC build tests saved states here). Headless runs do not wait for
   the blank, so what passes between two calls is the game's own work. svcGetSystemTick counts at 268 MHz whatever the
   processor's speed. */
void Port_SyncTest(unsigned blank) {
    u64 now = svcGetSystemTick();
    static int state = -2;
    sBeat++;
    int s = Port_BattleSeqState();
    static u64 waited;
    static FileCounts files;
    u64 wait = gVideo.gameWait >= waited ? gVideo.gameWait - waited : gVideo.gameWait; /* (the report starts it again) */
    FileCounts f = gFiles;

    if (s != state) {
        if (state == 3) {
            result();
        }
        fprintf(stderr, "3ds: blank %u: battle sequence %d\n", blank, s);
        if (s == 0) { /* which fight: to recognise it */
            extern int Battle_GetMode(void), Battle_GetScript(void), Battle_GetStage(void), BattleSide_GetChara(int side);
            time_t t = time(NULL);
            char text[40];
            strftime(text, sizeof(text), "%d-%m-%Y %H:%M:%S", localtime(&t));
            fprintf(stderr, "3ds: fight on %s: mode %d, story fight %d (-1: none), stage %d, fighters %d and %d\n", text, Battle_GetMode(), Battle_GetScript(), Battle_GetStage(), BattleSide_GetChara(0), BattleSide_GetChara(1));
        }
        log_keep();
        state = s;
        sSum = sWorst = 0;
        sBlanks = 0;
    } else if (s == 3) {
        sSum += now - sLast;
        sTotal += now - sLast;
        sOver += now - sLast > SYSCLOCK_ARM11 / 60;
        if (now - sLast > sWorst) {
            sWorst = now - sLast;
            sWorstWas.waited = wait; sWorstWas.files = f.ticks - files.ticks; sWorstWas.reads = f.reads - files.reads; sWorstWas.kb = (f.bytes - files.bytes) >> 10;
        }
        sAll++;
        if (++sBlanks == 120) {
            Frame_Report();
        }
    }
    waited = gVideo.gameWait; files = gFiles;
    Panel_Show(!Port_ButtonsForMenu());
    if (aptShouldJumpToHome() || aptShouldClose()) { Video_Wait(); } /* (the chip is about to be taken away) */
    if ((blank & 15) == 0 && !aptMainLoop()) { /* the system's requests: HOME (which is the way out), sleep */
        fprintf(stderr, "3ds: blank %u: closed from HOME\n", blank);
        log_keep();
        quit(0);
    }
    {   /* the screen's 59.83 blanks a second, no more; time lost is not made up for beyond a few blanks */
        static u64 due;
        u64 t = svcGetSystemTick();
        due += BLANK_TICKS;
        if (due > t + BLANK_TICKS || due + SYSCLOCK_ARM11 / 15 < t) { due = t; }
        if (due > t) { svcSleepThread((s64)(due - t) * 1000000000ll / SYSCLOCK_ARM11); }
    }
    sLast = svcGetSystemTick();
}

/* The game and the PC layer end a run with exit() (link.py wraps it): keep the result on the screen. */
void __wrap_exit(int code) {
    result();
    Panel_Off();
    printf("\nfin de la prueba (%d)\n", code);
    fprintf(stderr, "3ds: end of the run, code %d\n", code);
    fflush(NULL);
    wait_start();
    quit(code);
    for (;;) {
    }
}

/* ----------------------------------------------------------------------------------------------- start-up */
static void line(int ok, const char *what, const char *detail) {
    printf("%s %s\n       %s\n", ok ? "\x1b[32m[ OK ]\x1b[0m" : "\x1b[31m[FALTA]\x1b[0m", what, detail);
    fprintf(stderr, "3ds: %s %s: %s\n", ok ? "ok" : "MISSING", what, detail);
}

int main(void) {
    bool isNew = false;
    char text[96];
    const char *error;
    int archives, tables;

    /* The PS2 cuts results toward zero; libctru sets round to nearest (the game's own code runs on this thread only) */
    __builtin_arm_set_fpscr(__builtin_arm_get_fpscr() | 3u << 22);
    gfxInitDefault();
    consoleInit(GFX_BOTTOM, NULL);
    APT_CheckNew3DS(&isNew);
    osSetSpeedupEnable(true); /* 804 MHz and the L2 cache on a New 3DS */
    mkdir("sdmc:/3ds", 0777);
    mkdir(DATA_ROOT, 0777);
    mkdir(DATA_ROOT "/saves", 0777);
    freopen(DATA_ROOT "/log.txt", "w", stderr);
    setvbuf(stderr, NULL, _IOLBF, 1024);
    log_begin();

    printf("Budokai Tenkaichi 3 para New 3DS\n\n");
    {
        time_t t = time(NULL);
        strftime(text, sizeof(text), "%d-%m-%Y %H:%M:%S", localtime(&t));
        fprintf(stderr, "3ds: started on %s; version of %s %s\n", text, __DATE__, __TIME__);
    }
    line(isNew, "Consola", isNew ? "New 3DS, 804 MHz" : "Old 3DS: no sera jugable");
    snprintf(text, sizeof(text), "%.1f MB lineales libres", linearSpaceFree() / 1048576.0);
    line(1, "Memoria", text);
    if (access(DATA_ROOT "/selftest.txt", F_OK) == 0) {
        extern int SelfTest(void); /* selftest.c */
        printf("%d fallos\n", SelfTest());
        fflush(NULL);
        wait_start();
        quit(0);
    }
    calibrate();
    archives = Files_Probe();
    snprintf(text, sizeof(text), "%d de 3 en " DATA_ROOT "/disc/DATA", archives);
    line(archives == 3, "Archivos AFS", text);
    tables = Tables_Load(&error);
    line(tables, "Tablas del juego", tables ? "leidas de tu disco y verificadas" : error);
    if (archives != 3 || !tables) {
        printf("\nCopia de tu disco USA (SLUS-21678)\nSLUS_216.78, BIN y DATA a\n" DATA_ROOT "/disc/\n");
        wait_start();
        quit(1);
    }

    setenv("BT3_DATA", DATA_ROOT, 1);
    setenv("BT3_SAVES", DATA_ROOT "/saves", 1);
    setenv("BT3_SETTINGS", DATA_ROOT "/settings.txt", 1);
    if (access(DATA_ROOT "/combate.txt", F_OK) == 0) { setenv("BT3_DEMO", "1", 1); }
    {   /* testing: "screen:38" enters that screen of the menus at once, everything unlocked (headless.c) */
        FILE *f = fopen(DATA_ROOT "/menu.txt", "r");
        if (f != NULL) {
            if (fscanf(f, "%95s", text) == 1) { setenv("BT3_TAG_MENU_TEST", text, 1); }
            fclose(f);
        }
    }
    setenv("BT3_STAGE_CLASSIC", "1", 1);
    setenv("BT3_SELECT_CLASSIC", "1", 1); /* the disc's own character and stage selects, not the PC port's */
    setenv("BT3_ASPECT", "5:3", 1); /* the top screen: 400 x 240 */
    if (!Video_Init()) {
        Fatal("No se pudo preparar el dibujo", "video.c");
    }
    gSound.verbose = access(DATA_ROOT "/debug.txt", F_OK) == 0;
    Input_Init();
    Panel_Choose(0);
    line(Sound_Init(), "Sonido", "mezclador de la consola u OpenDSP");
    Watch_Start();
    Panel_Show(0);
    log_keep();
    sLast = svcGetSystemTick();
    Game_EntryMain();
    return 0;
}

/* sdmc:/3ds/bt3/combate.txt, optional: "fighter fighter stage mode costume costume hand", the game's own numbers, for a
   CPU against CPU battle at once, to measure (hand 1: the first fighter is the controller's). Mode 7 is the attract demo, without the gauges. */
extern void __real_Demo_SetupBattle(void), Battle_ClearWork(void), BattleSetup_Finish(void);
extern void BattleSetup_SetRule(int screenMode, int mode, int bgm, int timeLimit, int announcer, int stage, int unk10);
extern void BattleSetup_SetSide(int side, int type, int a, int b, int c, int d, int e, void *f);
extern void BattleSetup_SetMember(int side, int n, int chara, int costume, int variant, int level, float health, void *items);
extern int CpuLevel_FromSetting(int level);
void __wrap_Demo_SetupBattle(void) {
    FILE *f = fopen(DATA_ROOT "/combate.txt", "r");
    int c[2] = {10, 147}, dress[2] = {0, 0}, stage = 29, mode = 0, hand = 0, n, i;
    __real_Demo_SetupBattle();
    if (f == NULL) { return; } /* (what the game's own demo picks) */
    n = fscanf(f, "%d %d %d %d %d %d %d", &c[0], &c[1], &stage, &mode, &dress[0], &dress[1], &hand);
    fclose(f);
    if (n < 2) { return; }
    Battle_ClearWork();
    BattleSetup_SetRule(0, mode, 0, 5, 4, stage, 0);
    for (i = 0; i < 2; i++) { BattleSetup_SetSide(i, hand && i == 0 ? 0 : 2, i, 1, 1, 1, 0, NULL); }
    for (i = 0; i < 2; i++) { BattleSetup_SetMember(i, 0, c[i], dress[i], 0, CpuLevel_FromSetting(2), 100.0f, NULL); }
    BattleSetup_Finish();
    fprintf(stderr, "3ds: battle: %d against %d, stage %d, mode %d\n", c[0], c[1], stage, mode);
}
