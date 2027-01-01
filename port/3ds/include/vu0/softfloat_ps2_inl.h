/* Found by src/port/vu0_a.c in place of port/src/softfloat_ps2_inl.h: add and multiply by the 3DS's own float unit.
   main.c sets the thread's FPSCR to 0x03C00000: results cut toward zero, tiny ones flushed to zero, an overflow gives
   the largest number. That is the PS2's arithmetic for every ordinary operand (selftest.c compares them bit for bit). */
#ifndef VFP_PS2_INL_H
#define VFP_PS2_INL_H
#include <stdint.h>
static inline float vfp_f(uint32_t u) { float f; __builtin_memcpy(&f, &u, 4); return f; }
static inline uint32_t vfp_u(float f) { uint32_t u; __builtin_memcpy(&u, &f, 4); return u; }
static inline uint32_t Sf_AddBits(uint32_t a, uint32_t b) { return vfp_u(vfp_f(a) + vfp_f(b)); }
static inline uint32_t Sf_MulBits(uint32_t a, uint32_t b) { return vfp_u(vfp_f(a) * vfp_f(b)); }
static inline int mode(int which) { (void)which; return 0; } /* none of the PC port's experiment switches */
#endif
