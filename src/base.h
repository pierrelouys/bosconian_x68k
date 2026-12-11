#ifndef BASE_H
#define BASE_H
/* Enemy bases (BOSC.X 0x80BE), enemy shots (0x0B26), score popups (0x8028 / 0x8070), aim angle (0x85E0). State lives in the program image. */
void bases_update(void);                         /* 0x80BE (calls 0x0B26 first) */
void popups_update(void);                        /* 0x8070 */
void popup_spawn(int x, int y, unsigned idx);    /* 0x8028: score popup + points from the table at 0x7FC8 */
unsigned aim_angle(int x, int y);                /* 0x85E0: angle byte from (x,y) to the player at (0x68,0x88) */
#endif
