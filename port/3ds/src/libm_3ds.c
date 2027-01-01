/* The game's maths functions (port/include/port_libm.h) on the 3DS: newlib's, on the hardware float unit. The PC
   build's versions (port/src/plat_libm.c) bridge to a software-float model of the PS2, which this port does not use. */
#include <math.h>

#define F1(n) float Port_##n(float x) { return n(x); }
#define F2(n) float Port_##n(float x, float y) { return n(x, y); }
F1(sinf) F1(cosf) F1(tanf) F1(asinf) F1(acosf) F1(atanf) F1(sqrtf) F1(floorf) F1(ceilf) F1(fabsf) F1(expf) F1(logf)
F2(atan2f) F2(powf) F2(fmodf)
double Port_pow(double x, double y) { return pow(x, y); }
