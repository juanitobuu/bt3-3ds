/* Forced into src/port/vu0_a.c and vu0_b.c after vu0_names.h: the routines port/3ds/src/vecfast.c replaces keep another
   name, and the second half's adds and multiplies are the float unit's, in place (VFP_IN_PLACE: vu0_b.c only). */
#undef Ref_Mtx_Mul
#define Ref_Mtx_Mul Slow_Mtx_Mul
#ifdef VFP_IN_PLACE
static inline float Vfp_Add(float a, float b) { return a + b; }
static inline float Vfp_Sub(float a, float b) { return a - b; }
static inline float Vfp_Mul(float a, float b) { return a * b; }
#define RefVu0_Add Vfp_Add
#define RefVu0_Sub Vfp_Sub
#define RefVu0_Mul Vfp_Mul
#endif
