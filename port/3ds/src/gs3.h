/* The picture on the 3DS, shared between its two halves:
     gslist.c  reads the display list the game built for the PS2 (DMA chain -> VIF1 -> GIF / VU1), keeps the GS's
               registers and texture memory, and says what is to be drawn;
     video.c   draws it with the 3DS's graphics chip (citro3d), on a thread of its own. */
#ifndef GS3_H
#define GS3_H
#include <stdint.h>

typedef struct { float x, y, s, t, q; uint32_t z; int u, v; uint8_t r, g, b, a; } GsVert; /* x, y in GS pixels */

typedef struct {
    uint64_t prim, primRaw, prmode, prmodecont, rgbaq, st, uv, texa;
    uint64_t tex0[2], tex1[2], clamp[2], xyoffset[2], scissor[2], alpha[2], test[2], frame[2], zbuf[2], fba[2];
    uint64_t bitbltbuf, trxpos, trxreg;
    float q;
    GsVert vtx[3];
    int vcount;
    int dirty;       /* a register that changes how things are drawn was written */
} GsRegs;
extern GsRegs G;

typedef struct {     /* of the last list, for the log */
    unsigned tags, vifs, regs, verts, batches, stripVerts, copied, uploads, uploadBytes, written, writtenBytes, unknown, interpreted;
} ListStats;
extern ListStats gList;

/* gslist.c */
void Gs3_Init(void);
void Gs3_Chain(uint32_t tadr, int tte);
void Gs3_Gif(const uint8_t *p, uint32_t qwc);
void Gs3_ListEnd(void);
/* What occupies a texture's place in GS memory: a number that stands for its content. GS3_DRAWN + n: a buffer the
   game drew into (n = its page), not something it uploaded. */
#define GS3_DRAWN 0xFFFFFE00u
uint32_t Gs3_TexGen(uint64_t tex0);
void Gs3_MarkDrawn(uint32_t fbp, int here); /* here: 0 = into a buffer this port does not have */
void Gs3_Settle(void);
uint32_t Gs3_Flash(uint64_t tex0); /* a colour (R lowest) to be added to what this texture holds; 0: none */
/* A texture in the 3DS's layout (8 x 8 tiles, last row first), alpha doubled (the GS's 0x80 is opaque): first the
   format that holds it, then the texels. w and h are at least 8. */
enum { TEX_8888, TEX_5551 = 2, TEX_565 = 3, TEX_LA8 = 5 }; /* (GPU_TEXCOLOR's numbers) */
int Gs3_Format(uint64_t tex0, uint64_t texa);
void Gs3_Decode(uint64_t tex0, uint64_t texa, uint32_t w, uint32_t h, int format, void *out);
void Gs3_DecodeSmall(uint64_t tex0, uint64_t texa, uint32_t w, uint32_t h, int small, int format, void *out); /* one texel of each 2 x 2 (small 1) or 4 x 4 (2): w and h are the small one's */

/* video.c: what gslist.c calls */
enum { VU_SKIN, VU_TOON, VU_SHINE, VU_SKINCOL, VU_STAGE, VU_SHADOW, VU_FIGHTER, VU_KSTAGE, VU_KSKIN, VU_KTOON, VU_KSHINE, VU_KFIGHTER };
void Video_Prim(int type, int ctx, const GsVert *v); /* 1 line, 3 triangle, 6 sprite */
/* Strips of the vertex programs. Video_More adds one to the group being gathered (0: something changed since); else
   Video_Layer takes the registers as they are for each of its layers, and Video_Strip starts a group (video.c). */
int Video_More(const float *verts, uint32_t count, uint32_t stride, int flagged, uint32_t version);
void Video_Layer(int i, int kind, int ctx);
void Video_Strip(int layers, const float *verts, uint32_t count, uint32_t stride, int flagged, const float *consts, uint32_t version);
/* The game's models are chains that never change, called from the list with their matrices: each is read once and kept in a
   form of the port's own, vertices for the chip and ready lists of indices. gslist.c reads a chain, video.c keeps it. */
typedef struct { const float *v; const uint32_t *h; uint32_t count; } KeptBatch; /* a strip: its vertices (48 bytes each), its header */
typedef struct { const float *v; uint32_t check, first, n, first3; uint16_t count; uint8_t solid, shine; float x, y, z, r; } KeptStrip;
typedef struct { const uint32_t *h; uint32_t strip, strips; } KeptGroup; /* strips with the same header */
typedef struct {
    uint32_t at, tag[4], head, last, bytes, batches;    /* where the chain is; what tells that it is still the same */
    uint32_t end;                                       /* the place in the arena behind its last vertex */
    int part, bad, arena, slot, strips, groups, look;   /* part: of a fighter, else a piece of the stage; bad: not kept */
    int solid;
    float x, y, z, r;                                   /* a ball around it */
    KeptStrip *strip;
    KeptGroup *group;
    uint16_t *index, *index3;                           /* as strips, and as triangles of three corners each */
    uint32_t seen[2], place[2][8];                      /* its matrices in this list and in the one before (video.c) */
    uint8_t places[2];
} Kept;
Kept *Video_Kept(const uint32_t *tag);                  /* NULL: not seen before, or changed */
Kept *Video_Keep(const uint32_t *tag, int part, const KeptBatch *b, int n); /* n 0: this chain cannot be kept */
int Video_KeptRoom(void);
void Video_KeptTaken(const void *p, uint32_t bytes);    /* the game gave this memory to something else */
void Video_KeptStage(Kept *k, const KeptGroup *g, int ctx, const float *consts, uint32_t version);
void Video_KeptPart(Kept *k, const KeptGroup *g, int layers, int how, const float *consts, uint32_t version); /* how: 1 = shine, 2 = the model for the shadow */
void Video_Marker(int effect);
void Video_TraceLine(const char *fmt, ...);
#endif
