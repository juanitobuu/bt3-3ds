/* The game's memory on the 3DS. The console is 32-bit, so a game address is an ordinary pointer and nothing has to sit
   where it sat on the PS2: the heap comes from the C library, and the hardware registers the game writes to are plain
   memory (build_game.py sends the game's 0x1000xxxx and 0x1200xxxx addresses to the two arrays below). */
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "n3ds.h"
#include "gs3.h"

uint8_t gPortHwRegs[0x10000] __attribute__((aligned(16))); /* 0x10000000: timers, DMA */
uint8_t gPortGsRegs[0x2000] __attribute__((aligned(16)));  /* 0x12000000: GS privileged registers */

/* The big blocks (the game's heap, where models and display lists live) come from linear memory, which the graphics chip
   reads directly: video.c draws the models from where the game keeps them. */
extern u32 __ctru_linear_heap, __ctru_linear_heap_size;
/* libctru gives linear memory out without a lock, and two threads ask for it, the game's and the drawing one: at the same time,
   they would leave its tree of blocks in pieces. (link.py puts these in its place.) */
static LightLock sLinear = 1; /* as LightLock_Init leaves it */
extern void *__real_linearAlloc(size_t size), *__real_linearMemAlign(size_t size, size_t align);
extern void __real_linearFree(void *p);
extern u32 __real_linearSpaceFree(void);
void *__wrap_linearAlloc(size_t size) { void *p; LightLock_Lock(&sLinear); p = __real_linearAlloc(size); LightLock_Unlock(&sLinear); return p; }
void *__wrap_linearMemAlign(size_t size, size_t align) { void *p; LightLock_Lock(&sLinear); p = __real_linearMemAlign(size, align); LightLock_Unlock(&sLinear); return p; }
void __wrap_linearFree(void *p) { LightLock_Lock(&sLinear); __real_linearFree(p); LightLock_Unlock(&sLinear); }
u32 __wrap_linearSpaceFree(void) { u32 n; LightLock_Lock(&sLinear); n = __real_linearSpaceFree(); LightLock_Unlock(&sLinear); return n; }
static void *zeroed(size_t size) {
    void *p = size >= 0x100000 ? linearMemAlign(size, 128) : NULL;
    if (p == NULL) {
        p = memalign(64, size); /* fighter resources ask for 64-byte alignment */
    }
    if (p != NULL) {
        memset(p, 0, size);
    }
    return p;
}

/* The game heap (Heap_Create asks for it once), and the port's own blocks for the game. */
void *Port_Malloc(size_t size) {
    void *p = zeroed(size);
    char text[64];
    if (p == NULL) {
        snprintf(text, sizeof(text), "%u KB para el juego", (unsigned)(size >> 10));
        Fatal("Memoria insuficiente", text);
    }
    return p;
}

int Port_PoolFree(unsigned addr);
void *Port_LowAlloc(size_t size) {
    return Port_Malloc(size);
}

void Port_LowFree(void *addr) { Port_PoolFree((unsigned)addr); }
unsigned Port_GameBigAlloc(int size) { (void)size; return 0; } /* added stages larger than the disc's: not here */
int Port_GameBigFree(unsigned addr) { (void)addr; return 0; }

/* Heap_Alloc, watched (link.py wraps it): the game does not check what it gets, so a request that does not fit is told
   here, with what fills the heap, before it turns into a write to address 0. */
typedef struct { uint32_t magic; int32_t used, fromTail; uint32_t align; int32_t size; uint32_t data; int32_t dataSize, unused; } HeapBlock;
extern HeapBlock *gHeapStart[2], *gHeapEnd[2];
extern void *__real_Heap_Alloc(int size, unsigned align, int fromTail, int heap);
static unsigned sHeapLow = ~0u; /* least free memory so far */

unsigned Heap_FreeBytes(void) {
    unsigned n = 0;
    char *b;
    for (b = (char *)gHeapStart[0]; b != NULL && b < (char *)gHeapEnd[0] && ((HeapBlock *)b)->size > 0; b += ((HeapBlock *)b)->size) {
        n += ((HeapBlock *)b)->used ? 0 : ((HeapBlock *)b)->size;
    }
    return n;
}
unsigned Heap_LowestFree(void) { return sHeapLow; }

void *__wrap_Heap_Alloc(int size, unsigned align, int fromTail, int heap) {
    void *p = __real_Heap_Alloc(size, align, fromTail, heap);
    unsigned n;
    char *b;

    if (p == NULL && size > 0) {
        fprintf(stderr, "3ds: heap: no room for %d bytes (align %u) asked from %p; %u free of %d; blocks from 64 KB:\n", size, align,
                __builtin_return_address(0), Heap_FreeBytes(), (int)((char *)gHeapEnd[0] - (char *)gHeapStart[0]));
        for (b = (char *)gHeapStart[0]; b < (char *)gHeapEnd[0] && ((HeapBlock *)b)->size > 0; b += ((HeapBlock *)b)->size) {
            if (((HeapBlock *)b)->size >= 0x10000) {
                fprintf(stderr, "3ds:   %p %s %d\n", b, ((HeapBlock *)b)->used ? "used" : "free", ((HeapBlock *)b)->size);
            }
        }
    } else if (size >= 0x10000 && (n = Heap_FreeBytes()) < sHeapLow) {
        sHeapLow = n;
    }
    if (p != NULL) { Video_KeptTaken(p, (unsigned)size); }
    return p;
}

/* The effects' blocks (src/battle/btl_pool.c), which the PC port takes one by one instead of from the PS2's fixed
   arenas. Not Port_GameBigAlloc: Heap_Alloc asks that first for every large block of its own. */
unsigned Port_PoolAlloc(int size) { return (unsigned)zeroed((size_t)size); }
int Port_PoolFree(unsigned addr) {
    if (addr - __ctru_linear_heap < __ctru_linear_heap_size) { linearFree((void *)addr); } else { free((void *)addr); }
    return 1;
}
