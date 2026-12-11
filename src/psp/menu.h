#ifndef PSP_MENU_H
#define PSP_MENU_H
/* PSP settings menu (SELECT). Port-only, not part of the original game. */
void menu_init(void);                          /* loads the firmware font */
unsigned menu_input(unsigned buttons);         /* once per frame, PSP_CTRL_* with the stick already folded into the d-pad bits;
                                                  returns the buttons the game may see (none while the menu is open) */
int menu_active(void);                         /* the game is frozen while this is 1 */
void menu_draw(void);                          /* inside the GE list, over the scaled picture */
#endif
