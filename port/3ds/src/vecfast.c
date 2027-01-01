/* The vector library's hottest routine on the VFP. The reference (src/port/vu0_a.c) plays the VU0's instructions one by
   one; it is linked too, as Slow_Mtx_Mul, and selftest.c compares the two. The PS2's registers are left as the
   original leaves them (vf4..vf7: a, vf8..vf11: the product), since later routines of the library may read them. */
#include <stdint.h>
#include <string.h>
#include "port/vu0_a.h"

void Mtx_Mul(float *dst, const float *a, const float *b) {
    float r[16];
    int i;

    for (i = 0; i < 16; i += 4) { /* row i of the product: b's row i times a */
        float x = b[i], y = b[i + 1], z = b[i + 2], w = b[i + 3];
        r[i] = a[0] * x + a[4] * y + a[8] * z + a[12] * w;
        r[i + 1] = a[1] * x + a[5] * y + a[9] * z + a[13] * w;
        r[i + 2] = a[2] * x + a[6] * y + a[10] * z + a[14] * w;
        r[i + 3] = a[3] * x + a[7] * y + a[11] * z + a[15] * w;
    }
    memcpy(&gRefVu0.vf[4], a, 64);
    memcpy(&gRefVu0.vf[8], r, 64);
    memcpy(dst, r, 64); /* (last: dst may be a or b) */
}

/* What src/port/vu0_a.c asks of the port: a division (by zero: the largest number, never infinity) and the whole-number
   root of a value below 2^48, which a double holds exactly. */
uint32_t RefVu0_DivBits(uint32_t a, uint32_t b) {
    float x, y;
    if (((b >> 23) & 0xFF) == 0) { return ((a ^ b) & 0x80000000u) | 0x7F7FFFFFu; }
    memcpy(&x, &a, 4);
    memcpy(&y, &b, 4);
    x /= y;
    memcpy(&a, &x, 4);
    return a;
}
uint64_t Port_FastIsqrt48(uint64_t n) { return (uint32_t)__builtin_sqrt((double)n); }
/* (in place inside vu0_a.c; the rest of the port's maths calls them) */
#include "../include/vu0/softfloat_ps2_inl.h"
uint32_t RefVu0_AddBits(uint32_t a, uint32_t b) { return Sf_AddBits(a, b); }
uint32_t RefVu0_MulBits(uint32_t a, uint32_t b) { return Sf_MulBits(a, b); }
/* four components at once: ordinary numbers in, so as floats */
typedef const float *Four;
void Port_Vu0Add4(Four a, Four b, float *out) {
    float x = a[0] + b[0], y = a[1] + b[1], z = a[2] + b[2], w = a[3] + b[3];
    out[0] = x, out[1] = y, out[2] = z, out[3] = w;
}
void Port_Vu0Mul4(Four a, Four b, float *out) {
    float x = a[0] * b[0], y = a[1] * b[1], z = a[2] * b[2], w = a[3] * b[3];
    out[0] = x, out[1] = y, out[2] = z, out[3] = w;
}
void Port_Vu0Madd4(Four acc, Four a, Four b, float *out) {
    float x = acc[0] + a[0] * b[0], y = acc[1] + a[1] * b[1], z = acc[2] + a[2] * b[2], w = acc[3] + a[3] * b[3];
    out[0] = x, out[1] = y, out[2] = z, out[3] = w;
}
/* 0: "do it the long way". Mtx_Mul above is what the game calls; the long way is the self-test's reference. */
int Port_FastMtxMul(void) { return 0; }
