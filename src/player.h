#ifndef PLAYER_H
#define PLAYER_H
#include <stdint.h>
/* Player ship, shots, scroll and map collisions of BOSC.X (0x7602..0x7C2C, 0x90CC). All state lives in the program image (world_peek16 / world_poke16). */
void player_pad(unsigned held);          /* current TI_* input bits (0x773E reads the keyboard/joystick; the port feeds the pad) */
unsigned player_rng(void);               /* 0x90CC */
void player_update(void);                /* 0x7910: ship control, ship sprite, ship-vs-map, death animation, shot spawn, shot update */
void scroll_update(void);                /* 0x7602 (+0x7046 tile-refresh state, 0x7716 radar marker) */
int  map_hit(int x, int y);              /* 0x71BC: shot/ship point against the map: 0 none, 1 asteroid piece destroyed, 2 solid */
int  map_hit_box6(int x, int y);         /* 0x7298: four corners +-6 */
int  map_hit_ship(int x, int y);         /* 0x72D0: four corners +-4 */
int  bullet_hit_point(int x, int y);     /* 0x7BAA: a shot near (x,y) is consumed */
int  player_zone_hit(int x, int y);      /* 0x78DE */
void scroll_regs(int *gx, int *gy, int *sx, int *sy);   /* graphic plane scroll (0x30/0x32) and star page scroll (0x34/0x36) */
#include "enemy.h"
void radar_sprite(unsigned d1, unsigned d2, unsigned pat);   /* 0x7716: world position -> radar dot, in front of the panel */
#endif
