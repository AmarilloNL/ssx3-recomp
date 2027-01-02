/* What differs between the SSX 3 releases the port builds from: where things are in their
 * default.xbe. Both were built from the same code with the same Xbox SDK (XDK 5558, the same D3D),
 * so only addresses differ; scripts/port-addresses.py finds one release's in the other.
 *
 * src/release/<release>.c defines these, and the hooks under that release's function names;
 * scripts/regen.py picks that file by the XBE's SHA-1 and hands it to the recompiler and the
 * build (src/recomp/gen/ssx3_release.c). */
#ifndef SSX3_RELEASE_H
#define SSX3_RELEASE_H
#include <stdint.h>

extern const char ssx3_release_name[];   /* "SSX 3 (Europe)", "SSX 3 (USA)" */
extern const uint32_t ssx3_entry_va;     /* the XBE's entry point, for the boot log */
extern const uint32_t ssx3_d3d_device;   /* D3D's global device pointer (a guest address) */

/* The hooks' bodies (src/recomp_manual.c), called from the release file's sub_XXXXXXXX shims. */
void ssx3_block_on_time(void);           /* D3D BlockOnTime(fence, flags), before it runs */
/* D3D KickOff's hand-over to the GPU without the PFB flush wait (the release file's sub_ is this): the
 * put mirror block, the pending-wait word, the return address after the wait's call, the wait */
void ssx3_kickoff_nowait(void);
extern const uint32_t ssx3_kick_mirror, ssx3_kick_pending, ssx3_kick_ret;
extern void (*const ssx3_kick_wait)(void);
extern void (*const ssx3_d3d_kickoff)(void);   /* D3D: a fence at the pushbuffer's end, and off to the GPU (argument 0) */
void ssx3_movie_present(void);           /* the movie player's present, at its entry */
void ssx3_half_rate(void);               /* after the race update that sets the 30 fps lock */
extern const uint32_t ssx3_main_loop;    /* the main loop's object pointer (its +0x38: the 30 fps lock) */

/* Cheats (F1 > Cheats): the game's rule flags (a dword of bits, read by its rule checks); bit 0 is
 * My Rules' "Unlimited boost". */
extern const uint32_t ssx3_rule_flags;

/* The game's controller slots: 4 of 32 bytes (sub_00051020's table in Europe); a slot's byte at +0x0A is
 * its Options > Controller Settings layout, 0 Default, 1 Pro (slot 0: Controller 1P, slot 1: 2P). */
extern const uint32_t ssx3_pad_slots;

/* The game's saved copy of its packed options (8 bytes; the live ones are 8 bytes after the rule flags):
 * opening its Options menu puts the live ones back from it (sub_00050700 in Europe). */
extern const uint32_t ssx3_options_saved;

/* The race HUD's wipeout prompt: four strings of 16 bytes, "RECOVER = @i", "@g", "@l1", "@x" (the HUD
 * picks one by the controller layout, #8); @name is a button picture of the HUD font. */
extern const uint32_t ssx3_recover_prompts;
/* The HUD's names (hashes) of the pictures beside the wipeout meter: X's (Default), then LT's (Pro); its
 * setup loads them from these. */
extern const uint32_t ssx3_recover_pics;
void ssx3_hud_prompts(void);             /* at the start of the race HUD's setup (main.c) */

/* The movies still to play at start, a dword of bits: 1 the EA logo, 2 THX's, 4 the intro (7 in the XBE;
 * sub_00080730 in Europe plays the lowest and clears it). */
extern const uint32_t ssx3_boot_movies;
extern const uint32_t ssx3_lightning;   /* the level's "Enable Lightning": 0, no lightning */

/* Infinite money: each rider's money, a dword in the riders' records (0xF88 bytes each, 10 riders a
 * player, 2 players). Unlock all: the game's own cheat code check (the Options cheat screen's; cdecl,
 * (const char *code), al = 1 when it took one), and the pointer it makes its unlock managers behind
 * (0 until the game made them). */
extern const uint32_t ssx3_money;
extern const uint32_t ssx3_stat_defaults;
extern void (*const ssx3_cheat_check)(void);
extern const uint32_t ssx3_managers;
void ssx3_cheats_tick(void);             /* on the game's thread (BlockOnTime): runs Unlock all */
void ssx3_rider_rules(void);             /* the race start's rules for a player's rider, at its entry */
extern volatile uint32_t g_ssx3_rider1, g_ssx3_rider1_vt;   /* player 1's rider, its vtable then */

void ssx3_race_update_enter(void);      /* at the race update's entry: g_ssx3_players */
extern volatile uint32_t g_ssx3_players;
/* split screen wider than 16:9: around the 2D renderer's quad (0) and text (1) methods */
void ssx3_hud2d_enter(int kind);
void ssx3_hud2d_exit(void);
extern volatile long g_ssx3_hud2d_moves;
extern const uint32_t ssx3_hud_code[2], ssx3_hud_shared[2][2], ssx3_hud_bar_ret, ssx3_hud_text_items[2][2];
extern const uint32_t ssx3_hud_places[6], ssx3_hud_combo[5], ssx3_hud_recover[6];
void ssx3_race_running(void);           /* after the race update's check (al: 1 the race runs) */
/* The 3D view's screen mode, around the game's: wider than 16:9, its horizontal factor follows the aspect. */
void ssx3_screen_mode_enter(void);
void ssx3_screen_mode(void);
void ssx3_screen_view(int race);   /* per flip: a race frame or not */

#endif
