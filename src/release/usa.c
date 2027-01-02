/* SSX 3 (USA), original Xbox: default.xbe SHA-1 f077e2884e4d72a7d1e06bcfe6075aebfe6e63ab
 * (version 1, built 2003-09-19 19:15 UTC from d:\ssx\code\xbox).
 *
 * Each address is the Europe one's (src/release/europe.c) found in this XBE by
 * scripts/port-addresses.py: the same code, one match each.
 *
 * The recompiler reads this file's sub_XXXXXXXX names (scripts/regen.py --exclude-manual): keep each
 * definition on one line, as below. What the hooks do: src/recomp_manual.c. */
#include "../ssx3_release.h"

const char ssx3_release_name[] = "SSX 3 (USA)";
const uint32_t ssx3_entry_va = 0x00181A22u;
const uint32_t ssx3_d3d_device = 0x00245CF8u;

/* D3D BlockOnTime (Europe 0x00234BE0) */
extern void sub_0022F800_gen(void);
void sub_0022F800(void) { ssx3_block_on_time(); sub_0022F800_gen(); }
/* D3D KickOff (Europe 0x00234B30) */
extern void sub_0022F750(void);
void (*const ssx3_d3d_kickoff)(void) = sub_0022F750;

/* the movie player's present (Europe 0x00171410; called by sub_00171700) */
void sub_00171360_enter(void) { ssx3_movie_present(); }

/* the race's per-frame update, which sets the main loop's 30 fps lock (Europe 0x000CC8F0); the loop's object pointer (made by sub_002053B0; Europe 0x003A930C) */
extern void sub_000CC290_gen(void);
void sub_000CC290(void) { ssx3_race_update_enter(); sub_000CC290_gen(); ssx3_half_rate(); }
const uint32_t ssx3_main_loop = 0x0037E18Cu;

/* the rule flags (Europe 0x00367FB4; read by sub_00011B80, the same code) */
const uint32_t ssx3_rule_flags = 0x00339254u;
const uint32_t ssx3_pad_slots = 0x0033927Cu;   /* scripts/port-addresses.py data=0x00051030:0x00367FDC */
const uint32_t ssx3_options_saved = 0x003168A0u;   /* data=0x000506EB:0x00345600 */
const uint32_t ssx3_recover_prompts = 0x0028C830u;   /* Europe 0x00292F20: the same four strings */
const uint32_t ssx3_recover_pics = 0x00339B30u;      /* Europe 0x00368900 (set at 0x002222F0) */
const uint32_t ssx3_boot_movies = 0x002F9098u;       /* Europe 0x003083B8 (names: data=0x000807BA:0x003083BC) */
void sub_000AC050_enter(void) { ssx3_hud_prompts(); }   /* Europe sub_000AC090 (port-addresses.py) */

/* money (Europe 0x003474B4, read by sub_0004DFB0); the cheat code check (Europe 0x0008E270); its
 * managers' pointer (Europe 0x00363DF0, made by sub_0004BD20) */
const uint32_t ssx3_money = 0x00318754u;
/* the stats a new game starts from (Europe 0x00368100, copied by sub_00055D20) */
const uint32_t ssx3_stat_defaults = 0x003393A0u;
extern void sub_0008E210(void);
void (*const ssx3_cheat_check)(void) = sub_0008E210;
/* the race start's rules for one player's rider (rider, player), called by sub_000139C0 (Europe 0x00013370, the same) */
void sub_00013370_enter(void) { ssx3_rider_rules(); }

const uint32_t ssx3_managers = 0x00335090u;
const uint32_t ssx3_lightning = 0x0030A60Cu;   /* Europe 0x0033D014 */

/* D3D KickOff's hand-over to the GPU, without its PFB flush wait (Europe sub_00234A10) */
void sub_0022F630(void) { ssx3_kickoff_nowait(); }
const uint32_t ssx3_kick_mirror = 0x00245800u, ssx3_kick_pending = 0x00245850u, ssx3_kick_ret = 0x0022F699u;
extern void sub_0022AA50(void);
void (*const ssx3_kick_wait)(void) = sub_0022AA50;

/* the split-screen HUD (Europe sub_001E73E0, sub_001F0760; this race HUD sits 0x40 lower) */
extern void sub_001B9E90_gen(void);
void sub_001B9E90(void) { ssx3_hud2d_enter(0); sub_001B9E90_gen(); ssx3_hud2d_exit(); }
extern void sub_001C3220_gen(void);
void sub_001C3220(void) { ssx3_hud2d_enter(1); sub_001C3220_gen(); ssx3_hud2d_exit(); }
const uint32_t ssx3_hud_code[2] = { 0x000A8FC0u, 0x000B3010u };
const uint32_t ssx3_hud_shared[2][2] = { { 0x000A9420u, 0x000A96F7u }, { 0x000AB530u, 0x000ABB4Cu } };
const uint32_t ssx3_hud_bar_ret = 0x000B2604u;
const uint32_t ssx3_hud_text_items[2][2] = { { 0x000AA240u, 0x000AA760u }, { 0x000AAA10u, 0x000AAC90u } };
const uint32_t ssx3_hud_places[6] = { 0x000A940Cu, 0x000A995Au, 0x000AE692u, 0x000AE80Bu, 0x000B2BD7u, 0x000B2D89u };
const uint32_t ssx3_hud_combo[5] = { 0x000A98CAu, 0x000A9AB5u, 0x000B0E48u, 0x000B113Cu, 0x000B17C7u };
const uint32_t ssx3_hud_recover[6] = { 0x000B04A5u, 0x000AD7FFu, 0x000AD9FAu, 0x000ADBBCu, 0x000ADD62u, 0x000ADE6Fu };

extern void sub_000CBD70_gen(void);
void sub_000CBD70(void) { sub_000CBD70_gen(); ssx3_race_running(); }   /* Europe sub_000CBB10 (the same call in the race update) */

/* the 3D view's screen mode (thiscall (mode): 0 4:3, 1 letterbox, 2 widescreen) */
extern void sub_001B9D20_gen(void);
void sub_001B9D20(void) { ssx3_screen_mode_enter(); sub_001B9D20_gen(); ssx3_screen_mode(); }   /* Europe sub_001E7270 (port-addresses.py) */
