/* Forced in front of every source, before port_compat.h: the PS2's own sizes where the PC port has larger ones. */
#ifndef N3DS_GAME_H
#define N3DS_GAME_H
/* Takes over include/battle/tag_capacity.h: two fighters at a time, as on the disc (the PC port: 15, for its Tag Team
   mode; their file buffers alone take 48 MB). */
#define TAG_CAPACITY_H
#define TAG_ACTOR_CAPACITY 2
#define TAG_SHADOW_CAPACITY (TAG_ACTOR_CAPACITY + 2)
#define TAG_ADX_CAPACITY (2 + 2 * TAG_ACTOR_CAPACITY)
#endif
