/* The console's buttons as the PS2 controller in port 1 (port/src/plat_stub.c asks for the 18 bytes of a DualShock 2;
   the other ports stay idle). Buttons keep their place: A is circle, B cross, X triangle, Y square, L/R are L1/R1 and
   ZL/ZR are L2/R2; Circle Pad and C-Stick are the two sticks. The stick clicks, which the console lacks, are the two
   buttons on the touch screen (panel.c): R3 alone, and L3 with R3; the game has no use for L3 alone.
   In menus A confirms and B goes back, as on every Nintendo console: they are the PS2's cross and triangle there. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "n3ds.h"

enum { SELECT = 1, L3 = 2, R3 = 4, START = 8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, L2 = 0x100, R2 = 0x200, L1 = 0x400, R1 = 0x800,
       TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000 }; /* include/sys/pad.h */
static const struct { u32 key; unsigned pad; } kMap[] = {
    {KEY_A, CIRCLE}, {KEY_B, CROSS}, {KEY_X, TRIANGLE}, {KEY_Y, SQUARE}, {KEY_L, L1}, {KEY_R, R1}, {KEY_ZL, L2}, {KEY_ZR, R2},
    {KEY_DUP, UP}, {KEY_DDOWN, DOWN}, {KEY_DLEFT, LEFT}, {KEY_DRIGHT, RIGHT}, {KEY_START, START}, {KEY_SELECT, SELECT}};

/* A stick's axis as the PS2's byte (0x80 at rest); `full`: what the console's stick reaches along an axis. The game cuts
   a wide dead zone (50 of 127), so nothing is cut here. */
static uint8_t axis(int v, int full) {
    v = 128 + v * 127 / full;
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

/* For tests without hands: sdmc:/3ds/bt3/mandos.txt, lines "read keys lx ly rx ry touchx" (keys: libctru's KEY_ bits in
   hexadecimal), each in force from that read of the controller until the next line's. After a last line without keys the
   buttons are the player's again. */
static FILE *sScript;
static struct { unsigned at; u32 keys; int lx, ly, rx, ry, touch; } sNow, sNext;
static int script(unsigned read) {
    static int tried, ended;
    if (!tried) {
        tried = 1;
        sScript = fopen(DATA_ROOT "/mandos.txt", "r");
        sNext.at = 0;
        if (sScript != NULL) { fprintf(stderr, "3ds: controls come from mandos.txt\n"); }
    }
    while (sScript != NULL && read >= sNext.at) {
        sNow = sNext;
        if (fscanf(sScript, "%u %lx %d %d %d %d %d", &sNext.at, &sNext.keys, &sNext.lx, &sNext.ly, &sNext.rx, &sNext.ry, &sNext.touch) != 7) {
            sNext.at = ~0u;
            ended = 1;
        }
    }
    return sScript != NULL && !(ended && sNow.keys == 0);
}

extern int Port_ButtonsForMenu(void); /* neutral.c */

int Port_PadRead(int socket, unsigned char *data) {
    static unsigned reads;
    circlePosition left, right;
    touchPosition touch;
    u32 keys, spot;
    unsigned pad = 0, i;
    int menu;

    if (socket != 0) {
        return 0; /* idle */
    }
    hidScanInput();
    keys = hidKeysHeld();
    hidCircleRead(&left);
    irrstCstickRead(&right);
    hidTouchRead(&touch);
    if (script(reads++)) {
        keys = sNow.keys;
        left.dx = sNow.lx; left.dy = sNow.ly; right.dx = sNow.rx; right.dy = sNow.ry; touch.px = sNow.touch; touch.py = 200;
    }
    menu = Port_ButtonsForMenu();
    spot = keys & KEY_TOUCH ? Panel_Touch(menu, touch.px, touch.py) : 0;
    if (spot & (PANEL_30 | PANEL_60)) { Panel_Choose(spot); spot = 0; }
    if (gSound.verbose) { /* (debug.txt) */
        static u32 old;
        u32 now = keys & 0xFFFFCFFF & ~(KEY_CPAD_UP | KEY_CPAD_DOWN | KEY_CPAD_LEFT | KEY_CPAD_RIGHT | KEY_CSTICK_UP | KEY_CSTICK_DOWN | KEY_CSTICK_LEFT | KEY_CSTICK_RIGHT);
        now |= abs(left.dx) + abs(left.dy) > 60 ? KEY_CPAD_UP : 0;
        now |= abs(right.dx) + abs(right.dy) > 60 ? KEY_CSTICK_UP : 0;
        if (now != old) {
            fprintf(stderr, "3ds: read %u: keys %08lx, Circle Pad %d %d, C-Stick %d %d, touch %d %d\n", reads, now, left.dx, left.dy, right.dx, right.dy, touch.px, touch.py);
            old = now;
        }
    }
    for (i = 0; i < sizeof(kMap) / sizeof(kMap[0]); i++) {
        if (keys & kMap[i].key) { pad |= kMap[i].pad; }
    }
    if (menu) {
        pad &= ~(CIRCLE | CROSS | TRIANGLE);
        pad |= (keys & KEY_A ? CROSS : 0) | (keys & KEY_B ? TRIANGLE : 0) | (keys & KEY_X ? CIRCLE : 0);
    }
    pad |= spot == PANEL_CHANGE ? R3 : spot == PANEL_SWITCH ? L3 | R3 : 0;
    gPanelKeys = (keys & 0xFFFF & ~(u32)(PANEL_CHANGE | PANEL_SWITCH)) | spot | (left.dx > 60 ? KEY_CPAD_RIGHT : left.dx < -60 ? KEY_CPAD_LEFT : 0) | (left.dy > 60 ? KEY_CPAD_UP : left.dy < -60 ? KEY_CPAD_DOWN : 0);
    data[0] = (uint8_t)~pad; /* 0 = down */
    data[1] = (uint8_t)(~pad >> 8);
    data[2] = axis(right.dx, 130);
    data[3] = axis(-right.dy, 130); /* the PS2's grows downward */
    data[4] = axis(left.dx, 145);
    data[5] = axis(-left.dy, 145);
    memset(data + 6, 0, 12); /* how hard each button is pressed: the game does not look */
    return 18;
}

void Input_Init(void) {
    irrstInit(); /* ZL, ZR and the C-Stick */
}
