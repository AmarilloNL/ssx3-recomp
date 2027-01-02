/* SSX 3 (Europe) (En,Fr,De,Es), original Xbox: default.xbe SHA-1 1ad088aae763854a54a3f61dc53b13b972debdd1
 * (version 2, built 2003-09-19 19:24 UTC from d:\ssx\code\xbox_eu).
 *
 * The recompiler reads this file's sub_XXXXXXXX names (scripts/regen.py --exclude-manual): keep each
 * definition on one line, as below. What the hooks do: src/recomp_manual.c. */
#include "../ssx3_release.h"

const char ssx3_release_name[] = "SSX 3 (Europe)";
const uint32_t ssx3_entry_va = 0x00181AD2u;
const uint32_t ssx3_d3d_device = 0x0024B0D8u;

/* D3D KickOff's hand-over to the GPU, without its PFB flush wait */
void sub_00234A10(void) { ssx3_kickoff_nowait(); }
const uint32_t ssx3_kick_mirror = 0x0024ABE0u, ssx3_kick_pending = 0x0024AC30u, ssx3_kick_ret = 0x00234A79u;
extern void sub_0022FE30(void);
void (*const ssx3_kick_wait)(void) = sub_0022FE30;

/* the 2D renderer's quad (n, verts) and text (font, x, y, ...) methods; the race HUD's code, its timer and
 * song title, its progress bar's call, its centred text (trick names) */
extern void sub_001E73E0_gen(void);
void sub_001E73E0(void) { ssx3_hud2d_enter(0); sub_001E73E0_gen(); ssx3_hud2d_exit(); }
extern void sub_001F0760_gen(void);
void sub_001F0760(void) { ssx3_hud2d_enter(1); sub_001F0760_gen(); ssx3_hud2d_exit(); }
const uint32_t ssx3_hud_code[2] = { 0x000A9000u, 0x000B3050u };
const uint32_t ssx3_hud_shared[2][2] = { { 0x000A9460u, 0x000A9737u }, { 0x000AB570u, 0x000ABB8Cu } };
const uint32_t ssx3_hud_bar_ret = 0x000B2644u;
const uint32_t ssx3_hud_text_items[2][2] = { { 0x000AA280u, 0x000AA7A0u }, { 0x000AAA50u, 0x000AACD0u } };
/* the race HUD's calls: the places (by the middle); the combo (its text -- the score too --, the points to the
 * score, its icons, the points from the trick's name); the recovery prompt (picture, button, bar, fill) */
const uint32_t ssx3_hud_places[6] = { 0x000A944Cu, 0x000A999Au, 0x000AE6D2u, 0x000AE84Bu, 0x000B2C17u, 0x000B2DC9u };
const uint32_t ssx3_hud_combo[5] = { 0x000A990Au, 0x000A9AF5u, 0x000B0E88u, 0x000B117Cu, 0x000B1807u };
const uint32_t ssx3_hud_recover[6] = { 0x000B04E5u, 0x000AD83Fu, 0x000ADA3Au, 0x000ADBFCu, 0x000ADDA2u, 0x000ADEAFu };

/* D3D BlockOnTime */
extern void sub_00234BE0_gen(void);
void sub_00234BE0(void) { ssx3_block_on_time(); sub_00234BE0_gen(); }
/* D3D KickOff: a fence at the end of the pushbuffer, which goes to the GPU */
extern void sub_00234B30(void);
void (*const ssx3_d3d_kickoff)(void) = sub_00234B30;

/* the movie player's present (called by sub_001717B0) */
void sub_00171410_enter(void) { ssx3_movie_present(); }

/* the race's per-frame update, which sets the main loop's 30 fps lock; the loop's object pointer (made by sub_001AD580) */
extern void sub_000CC8F0_gen(void);
void sub_000CC8F0(void) { ssx3_race_update_enter(); sub_000CC8F0_gen(); ssx3_half_rate(); }
const uint32_t ssx3_main_loop = 0x003A930Cu;

/* the rule flags (My Rules; bit 0 "Unlimited boost"; read by sub_00011B80..sub_00011BB0 and the rule checks) */
const uint32_t ssx3_rule_flags = 0x00367FB4u;
const uint32_t ssx3_pad_slots = 0x00367FDCu;
const uint32_t ssx3_options_saved = 0x00345600u;
/* the race HUD's four "RECOVER = @x" prompts (pointer table 0x0030C848, read by sub_000AC090) */
const uint32_t ssx3_recover_prompts = 0x00292F20u;
/* xbbt_x's and xbtr_L's hashes (set by sub_00222B80); sub_000AC090 loads them into its +0x4DC, +0x4E0, which
 * sub_000AD480 draws beside the meter */
const uint32_t ssx3_recover_pics = 0x00368900u;
/* the start movies' bits; their names follow it (0x003083BC: eabig, thx, intro_dj, intro) */
const uint32_t ssx3_boot_movies = 0x003083B8u;
void sub_000AC090_enter(void) { ssx3_hud_prompts(); }

/* rider 0's money (read by sub_0004DFE0); the cheat code check (called by the cheat screen at 0x00091663);
 * its managers' pointer (made by sub_0004BD50) */
const uint32_t ssx3_money = 0x003474B4u;
/* the stats a new game starts from, 3 sets of 10 riders x 7 (sub_00055D80 copies them into the records) */
const uint32_t ssx3_stat_defaults = 0x00368100u;
extern void sub_0008E270(void);
void (*const ssx3_cheat_check)(void) = sub_0008E270;
/* the race start's rules for one player's rider (rider, player), called by sub_000139C0 */
void sub_00013370_enter(void) { ssx3_rider_rules(); }

const uint32_t ssx3_managers = 0x00363DF0u;
const uint32_t ssx3_lightning = 0x0033D014u;   /* the level's "Enable Lightning" */

/* the race update's check (al = 1 while the race runs: not before the start, nor paused; called by sub_000CC8F0) */
extern void sub_000CBB10_gen(void);
void sub_000CBB10(void) { sub_000CBB10_gen(); ssx3_race_running(); }

/* the 3D view's screen mode (thiscall (mode): 0 4:3, 1 letterbox, 2 widescreen); its projection: sub_001EAB40 */
extern void sub_001E7270_gen(void);
void sub_001E7270(void) { ssx3_screen_mode_enter(); sub_001E7270_gen(); ssx3_screen_mode(); }
