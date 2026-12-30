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
    int widescreen;     /* 1: 16:9, the console's widescreen setting; 2: the screen's aspect (restart) */
    int interpolation;  /* 1: a frame drawn between each two, for 100 Hz+ screens (restart) */
    int cheat_boost;    /* 1: the game's own "Unlimited boost" rule held on (F1 > Cheats) */
    int cheat_no_knockdowns, cheat_super_ai, cheat_fast_recovery, cheat_head_start;   /* My Rules / handicaps */
    int cheat_stats;    /* 1: every rider's stats at the most (F1 > Cheats) */
    int cheat_gear;     /* 1: every rider owns every item (F1 > Cheats) */
    int cheat_uber, cheat_super_uber;   /* 1: player 1's uber meter held at UBER / SUPER (F1 > Cheats) */
    int cheat_trick_boost;   /* 1: player 1's Trick Boost pickup held on (F1 > Cheats) */
    int cheat_money;    /* 1: every rider's money held at 999,999 (F1 > Cheats) */
    int cheat_unlock;   /* 1: the game's unlock codes run every 5 s: riders, peaks, extras (F1 > Cheats) */
    int hd_textures;    /* 1: texture packs from <saves>\textures drawn (restart) */
    int dump_textures;  /* 1: every texture the game uses saved to <saves>\textures-dump */
    int lightning;      /* 0: no lightning */
    int controls_ps2;   /* 1.0/1.1's PS2 grab buttons: read once as the PS2 profile (ssx3_settings_load) */
    int controls_profile;   /* SSX3_PROFILE_*: the button layout played with (restart) */
    int binds[3][11];   /* each profile's SSX3_ACT_* -> SSX3_BTN_* bits (any of them does it; 0: none,
                         * recover: boost's) */
    int volume;         /* 0..100 */
    int vibration;      /* 1: controller rumble on */
    int skip_intro;     /* 1: the EA and THX logo movies at start are left out (#10) */
    int keyboard_player;    /* 0: the keyboard plays along with controller 1; 1: it is player 2 */
    int game_layout[2]; /* the game's own Controller 1P / 2P setting, 0 Default, 1 Pro: the game never loads
                         * its saved options at start, so the port keeps them (main.c, game_options_tick) */
    int game_options;   /* the game's packed options dword (sound, speed units, language); -1: none kept yet */
    int game_hud;       /* the game's options byte after it (HUD); -1: none kept yet */
    int win_x, win_y, win_w, win_h;   /* the windowed rectangle; w = 0: default */
} Ssx3Settings;

/* F1 > Controls: three layouts of the game's button actions, each the player's to change. */
enum { SSX3_PROFILE_XBOX, SSX3_PROFILE_PS2, SSX3_PROFILE_CUSTOM, SSX3_PROFILE_COUNT };
enum { SSX3_ACT_JUMP, SSX3_ACT_BOOST, SSX3_ACT_HANDPLANT, SSX3_ACT_TWEAK, SSX3_ACT_METHOD, SSX3_ACT_MUTE,
       SSX3_ACT_STALEFISH, SSX3_ACT_INDY, SSX3_ACT_PUNCH_L, SSX3_ACT_PUNCH_R, SSX3_ACT_RECOVER, SSX3_ACT_COUNT };
enum { SSX3_BTN_A = 1, SSX3_BTN_B = 2, SSX3_BTN_X = 4, SSX3_BTN_Y = 8, SSX3_BTN_LB = 16, SSX3_BTN_RB = 32,
       SSX3_BTN_LT = 64, SSX3_BTN_RT = 128, SSX3_BTN_ALL = 255 };
extern const char *const ssx3_profile_names[SSX3_PROFILE_COUNT];   /* "Xbox", "PS2", "Custom" */
extern const char *const ssx3_action_names[SSX3_ACT_COUNT];        /* "Jump", ..., "Punch right" */
/* A profile's own layout (Custom: none), for Reset and the defaults. */
void ssx3_controls_preset(int profile, int out[SSX3_ACT_COUNT]);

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
