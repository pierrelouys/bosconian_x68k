#ifndef ENEMY_H
#define ENEMY_H
#include <stdint.h>
/* Enemy director (0x8C50), fighters (0x891E), formation attack (0x9230 / 0x9338), explosions, enemy shots, hit tests. State lives in the program image. */
void enemy_director(void);                              /* 0x8C50 (ends in the fighter update 0x891E) */
void drift_update(void);                                /* 0xAA2A: spawn (0xA8FE) and update (0xA92E) of the drifting objects at 0xA798 */
void explosions_big_update(void);                       /* 0x0BA6 */
void explosions_small_update(void);                     /* 0x0C12 */
void fx_explode(int big, int x, int y, int32_t d3, int32_t d4);   /* 0x0CFA (big) / 0x0D0E (small) via 0x0D22 */
int  enemy_hit_caa(int x, int y);                       /* 0x0CAA: x,y against the small explosions, radius 9 */
int  enemy_hit_cb0(int x, int y);                       /* 0x0CB0: same, radius 0x12 */
int  enemy_hit_a84(int x, int y);                       /* 0x0A84: x,y against enemy shots (the shot is consumed) */
int  enemy_hit_a8a0(int x, int y);                      /* 0xA8A0: x,y against the object table at 0xA798 */
void enemy_spawn_acc(int x, int y);                     /* 0x0ACC: cannon shot toward the ship */
void enemy_spawn_88c2(unsigned kind, int x, int y, unsigned angle);   /* 0x88C2: fighter slot (table 0x8768) */
#endif
