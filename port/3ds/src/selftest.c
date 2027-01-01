/* Checks that need no disc: run when DATA_ROOT/selftest.txt exists. The game's own maths and heap code runs here, on the
   console, against plain C; and the archive reader against a small archive made up by port/3ds/tools/try.sh. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "n3ds.h"
#include "../../src/softfloat_ps2_inl.h" /* the PC port's model of the PS2's numbers, in integers */

extern float RefVu0_Add(float a, float b), RefVu0_Mul(float a, float b);
extern uint32_t RefVu0_SqrtBits(uint32_t a);

extern void Mtx_Mul(float *out, float *a, float *b);
extern void Slow_Mtx_Mul(float *out, float *a, float *b);
extern void Vu0_Init(void);
extern float Vec3_Length(float *v);
extern float Mathf_SinFast(float x);
extern float Mathf_Sqrt(float x);
extern float Rand_Float01(void);
extern void Rand_SeedFloat(float seed);
extern void Heap_Create(void);
extern void *Heap_Alloc(int size, unsigned align, int fromTail, int heap);
extern void Heap_Free(void *p);
extern long Port_FileSize(const char *rel);
extern size_t Port_FileReadAt(const char *rel, long offset, void *buf, size_t bytes);
extern float gMathfSinCoef[4];
extern uint8_t gPortHwRegs[];

static int sBad;
static void check(int ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "MAL ", what);
    fprintf(stderr, "selftest: %s %s\n", ok ? "ok" : "FAILED", what);
    sBad += !ok;
}

int SelfTest(void) {
    static float a[16] __attribute__((aligned(16))), b[16] __attribute__((aligned(16))), out[16] __attribute__((aligned(16)));
    static float ref[16] __attribute__((aligned(16)));
    float worst = 0, x;
    float v[4] __attribute__((aligned(16))) = {3, 4, 12, 0};
    char text[8] = {0};
    void *p, *q;
    u64 t;
    int i, j, k, transposed = 1, direct = 1;

    Vu0_Init(); /* constants the library keeps in the VU0's registers */
    for (i = 0; i < 16; i++) {
        a[i] = (float)(i * 7 % 11) * 0.25f - 1.0f;
        b[i] = (float)(i * 5 % 13) * 0.5f - 2.0f;
    }
    Mtx_Mul(out, a, b);
    for (k = 0; k < 2; k++) { /* which side multiplies is the library's convention: one of the two has to fit */
        float *m = k ? b : a, *n = k ? a : b;
        for (i = 0; i < 4; i++) {
            for (j = 0; j < 4; j++) {
                ref[i * 4 + j] = m[i * 4] * n[j] + m[i * 4 + 1] * n[4 + j] + m[i * 4 + 2] * n[8 + j] + m[i * 4 + 3] * n[12 + j];
                if (fabsf(ref[i * 4 + j] - out[i * 4 + j]) > 1e-4f) {
                    *(k ? &transposed : &direct) = 0;
                }
            }
        }
    }
    check(direct || transposed, "Mtx_Mul");
    srand(1);
    for (k = 0, worst = 0; k < 2000; k++) { /* the fast one against the reference */
        for (i = 0; i < 16; i++) {
            a[i] = (float)(rand() % 20001 - 10000) / 100.0f;
            b[i] = (float)(rand() % 20001 - 10000) / 100.0f;
        }
        Mtx_Mul(out, a, b);
        Slow_Mtx_Mul(ref, a, b);
        for (i = 0; i < 16; i++) {
            worst = fmaxf(worst, fabsf(out[i] - ref[i]));
        }
    }
    fprintf(stderr, "selftest: Mtx_Mul differs from the reference by at most %g (values up to 40000)\n", worst);
    check(worst < 0.05f, "Mtx_Mul rapida = referencia");
    worst = 0;
    memcpy(ref, a, 64);
    Slow_Mtx_Mul(out, a, b);
    Mtx_Mul(a, a, b);
    for (i = 0; i < 16; i++) {
        worst = fmaxf(worst, fabsf(out[i] - a[i]));
    }
    check(worst < 0.05f, "Mtx_Mul sobre su propio operando");
    for (i = 0, k = 0, j = 0; i < 20000; i++) { /* the float unit against the PS2's numbers, bit for bit */
        union { float f; uint32_t u; } m, n, r;
        m.u = (uint32_t)rand() << 16 ^ (uint32_t)rand();
        n.u = (uint32_t)rand() << 16 ^ (uint32_t)rand();
        m.u = (m.u & 0x807FFFFF) | (uint32_t)(100 + rand() % 56) << 23; /* sizes a battle uses: 2^-27 to 2^28 */
        n.u = (n.u & 0x807FFFFF) | (uint32_t)(100 + rand() % 56) << 23;
        r.f = RefVu0_Mul(m.f, n.f);
        if (r.u != mul_core(m.u, n.u, 0) && k++ < 3) { fprintf(stderr, "selftest: %08lx * %08lx = %08lx, PS2 %08lx\n", m.u, n.u, r.u, mul_core(m.u, n.u, 0)); }
        r.f = RefVu0_Add(m.f, n.f);
        if (r.u != add_core(m.u, n.u, 0) && j++ < 3) { fprintf(stderr, "selftest: %08lx + %08lx = %08lx, PS2 %08lx\n", m.u, n.u, r.u, add_core(m.u, n.u, 0)); }
    }
    fprintf(stderr, "selftest: of 20000, %d products and %d sums are not the PS2's (FPSCR %08x)\n", k, j, __builtin_arm_get_fpscr());
    check(k == 0 && j == 0, "sumas y productos = PS2");
    check(RefVu0_SqrtBits(0x40000000) == 0x3FB504F3 && RefVu0_SqrtBits(0x40800000) == 0x40000000, "raiz = PS2");
    worst = 0;
    check(fabsf(Vec3_Length(v) - 13.0f) < 1e-3f, "Vec3_Length");
    check(fabsf(Mathf_Sqrt(2.0f) - 1.41421356f) < 1e-5f, "Mathf_Sqrt");
    if (gMathfSinCoef[3] != 0.0f) { /* (the coefficients come from the disc) */
        for (x = -3.0f; x < 3.0f; x += 0.1f) {
            worst = fmaxf(worst, fabsf(Mathf_SinFast(x) - sinf(x)));
        }
        check(worst < 0.01f, "Mathf_SinFast");
    }
    Rand_SeedFloat(0.1234141f);
    for (i = 0, k = 1; i < 1000; i++) {
        x = Rand_Float01();
        k &= x >= 0.0f && x < 1.0f;
    }
    check(k, "Rand_Float01");

    Heap_Create();
    p = Heap_Alloc(0x6CB800, 64, 0, 0); /* a stage's buffer, the largest block of a battle */
    q = Heap_Alloc(1000, 16, 1, 0);
    check(p != NULL && q != NULL && ((uintptr_t)p & 63) == 0, "Heap_Alloc: 28 MB y escenario de 7 MB");
    if (p != NULL) {
        memset(p, 0x5A, 0x6CB800);
        Heap_Free(p);
        check(Heap_Alloc(0x6CB800, 64, 0, 0) == p, "Heap_Free");
    }

    if (Port_FileSize("pzs3us1/00001.bin") == 5) { /* try.sh's own archive */
        check(Port_FileReadAt("pzs3us1/00001.bin", 1, text, 7) == 4 && strcmp(text, "undo") == 0, "AFS: lectura y limite");
        check(Port_FileSize("pzs3us1/00009.bin") == -1, "AFS: archivo inexistente");
    } else { /* the disc's: the same bytes in one read and in pieces, near the end of the 2.1 GB archive too */
        static const char *const names[] = {"pzs3us1/00001.bin", "pzs3us2/65200.bin"};
        for (i = 0; i < 2; i++) {
            long size = Port_FileSize(names[i]);
            char *whole = size > 0 ? malloc(size) : NULL, *part = size > 0 ? malloc(size) : NULL;
            size_t n = 0;
            k = whole != NULL && part != NULL && Port_FileReadAt(names[i], 0, whole, size) == (size_t)size;
            for (j = 0; k && j < size; j += 1000) {
                n += Port_FileReadAt(names[i], j, part + j, size - j < 1000 ? size - j : 1000);
            }
            check(k && n == (size_t)size && memcmp(whole, part, size) == 0, names[i]);
            free(whole);
            free(part);
        }
        check(Port_FileSize("pzs3us1/99999.bin") == -1, "AFS: archivo inexistente");
    }

    setenv("BT3_ASPECT", "5:3", 1);
    check(Video_Init() && Video_Test() == 0, "Imagen de prueba");

    t = svcGetSystemTick();
    for (i = 0; i < 100000; i++) {
        Mtx_Mul(out, a, b);
    }
    t = svcGetSystemTick() - t;
    printf("Mtx_Mul: %.2f us\n", (double)t / 100000 / (SYSCLOCK_ARM11 / 1e6));
    fprintf(stderr, "selftest: Mtx_Mul %.2f us; %d failed\n", (double)t / 100000 / (SYSCLOCK_ARM11 / 1e6), sBad);
    return sBad;
}
