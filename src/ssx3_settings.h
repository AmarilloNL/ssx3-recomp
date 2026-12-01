/* ssx3_settings.h -- the port's settings (F1 menu), kept in ssx3.toml next to
 * the exe. Loaded before the renderer starts; every change is saved at once. */
#ifndef SSX3_SETTINGS_H
#define SSX3_SETTINGS_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int display_mode;   /* NV2A_VK_DISPLAY_*: windowed, borderless, fullscreen */
    int render_scale;   /* 1..4: times the game's 640 x 480 */
    int antialiasing;   /* NV2A_VK_AA_*: off, FXAA, SMAA, MSAA 2x, MSAA 4x */
    int anisotropy;     /* 1 (off), 2, 4, 8, 16 */
    int fps_counter;    /* NV2A_VK_HUD_*: off, fps, fps + ms, ms */
    int vsync;          /* 1 on; read when the window opens (restart) */
    int widescreen;     /* 1: 16:9, the console's widescreen setting (restart) */
    int interpolation;  /* 1: a frame drawn between each two, for 100 Hz+ screens (restart) */
    int cheat_boost;    /* 1: the game's own "Unlimited boost" rule held on (F1 > Cheats) */
    int cheat_no_knockdowns, cheat_super_ai, cheat_fast_recovery, cheat_head_start;   /* My Rules / handicaps */
    int cheat_stats;    /* 1: every rider's stats at the most (F1 > Cheats) */
    int cheat_gear;     /* 1: every rider owns every item (F1 > Cheats) */
    int cheat_uber, cheat_super_uber;   /* 1: player 1's uber meter held at UBER / SUPER (F1 > Cheats) */
    int cheat_money;    /* 1: every rider's money held at 999,999 (F1 > Cheats) */
    int cheat_unlock;   /* 1: the game's unlock codes run every 5 s: riders, peaks, extras (F1 > Cheats) */
    int hd_textures;    /* 1: texture packs from <saves>\textures drawn (restart) */
    int dump_textures;  /* 1: every texture the game uses saved to <saves>\textures-dump */
    int controls_ps2;   /* 1: grabs on the four shoulder buttons, as on the PS2 (restart) */
    int volume;         /* 0..100 */
    int vibration;      /* 1: controller rumble on */
    int win_x, win_y, win_w, win_h;   /* the windowed rectangle; w = 0: default */
} Ssx3Settings;

extern Ssx3Settings g_ssx3_settings;

void ssx3_settings_load(void);   /* defaults, then ssx3.toml if there */
void ssx3_settings_save(void);
/* Hand the settings to the renderer and audio (any thread; they apply at the
 * next frame). Startup-only ones (VSync) go to the environment before the
 * window opens. */
void ssx3_settings_apply(int at_startup);

#ifdef __cplusplus
}
#endif

#endif
