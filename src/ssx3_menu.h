/* ssx3_menu.h -- the F1 settings menu (ssx3_menu.cpp). */
#ifndef SSX3_MENU_H
#define SSX3_MENU_H

/* Register the menu as the renderer's overlay; call after ssx3_settings_load
 * and before nv2a_vk_install. quit ends the game (the menu's Quit game),
 * restart starts it again (Restart to apply). */
void ssx3_menu_install(void (*quit)(void), void (*restart)(void));

#endif
