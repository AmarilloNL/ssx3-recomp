/* ssx3_settings.c -- see ssx3_settings.h. */
#include "ssx3_settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ssx3_host.h"

#include "nv2a_vk.h"
#include "apu_xaudio2.h"

void xbox_InputSetRumble(int on);   /* toolkit usb/ohci.c */
void xbox_InputSetKeyboardPlayer(int pad);   /* toolkit input/keyboard.c */
void ssx3_hdtex_apply(void);        /* ssx3_hdtex.cpp */

Ssx3Settings g_ssx3_settings;

static const struct {
    const char *key;
    int *value, lo, hi;
} kKeys[] = {
    { "display_mode", &g_ssx3_settings.display_mode, 0, 2 },
    { "render_scale", &g_ssx3_settings.render_scale, 1, 4 },
    { "antialiasing", &g_ssx3_settings.antialiasing, 0, 4 },
    { "anisotropy",   &g_ssx3_settings.anisotropy,   1, 16 },
    { "fps_counter",  &g_ssx3_settings.fps_counter,  0, 3 },
    { "vsync",        &g_ssx3_settings.vsync,        0, 1 },
    { "widescreen",   &g_ssx3_settings.widescreen,   0, 2 },
    { "interpolation", &g_ssx3_settings.interpolation, 0, 1 },
    { "cheat_unlimited_boost", &g_ssx3_settings.cheat_boost, 0, 1 },
    { "cheat_no_knockdowns", &g_ssx3_settings.cheat_no_knockdowns, 0, 1 },
    { "cheat_head_start", &g_ssx3_settings.cheat_head_start, 0, 1 },
    { "cheat_fast_recovery", &g_ssx3_settings.cheat_fast_recovery, 0, 1 },
    { "cheat_super_ai", &g_ssx3_settings.cheat_super_ai, 0, 1 },
    { "cheat_max_stats", &g_ssx3_settings.cheat_stats, 0, 1 },
    { "cheat_all_gear", &g_ssx3_settings.cheat_gear, 0, 1 },
    { "cheat_max_uber", &g_ssx3_settings.cheat_uber, 0, 1 },
    { "cheat_max_super_uber", &g_ssx3_settings.cheat_super_uber, 0, 1 },
    { "cheat_trick_boost", &g_ssx3_settings.cheat_trick_boost, 0, 1 },
    { "cheat_infinite_money", &g_ssx3_settings.cheat_money, 0, 1 },
    { "cheat_unlock_all", &g_ssx3_settings.cheat_unlock, 0, 1 },
    { "hd_textures", &g_ssx3_settings.hd_textures, 0, 1 },
    { "dump_textures", &g_ssx3_settings.dump_textures, 0, 1 },
    { "lightning", &g_ssx3_settings.lightning, 0, 1 },
    { "controls_ps2", &g_ssx3_settings.controls_ps2, 0, 1 },
    { "controls_profile", &g_ssx3_settings.controls_profile, 0, SSX3_PROFILE_COUNT - 1 },
    { "volume",       &g_ssx3_settings.volume,       0, 100 },
    { "vibration",    &g_ssx3_settings.vibration,    0, 1 },
    { "skip_intro",   &g_ssx3_settings.skip_intro,   0, 1 },
    { "keyboard_player", &g_ssx3_settings.keyboard_player, 0, 1 },
    { "game_controller_1p", &g_ssx3_settings.game_layout[0], 0, 1 },
    { "game_controller_2p", &g_ssx3_settings.game_layout[1], 0, 1 },
    { "game_options", &g_ssx3_settings.game_options, -1, 0x7FFFFFFF },
    { "game_hud", &g_ssx3_settings.game_hud, -1, 255 },
    { "window_x",     &g_ssx3_settings.win_x,        -100000, 100000 },
    { "window_y",     &g_ssx3_settings.win_y,        -100000, 100000 },
    { "window_w",     &g_ssx3_settings.win_w,        0, 100000 },
    { "window_h",     &g_ssx3_settings.win_h,        0, 100000 },
};

const char *const ssx3_profile_names[SSX3_PROFILE_COUNT] = { "Xbox", "PS2", "Custom" };
const char *const ssx3_action_names[SSX3_ACT_COUNT] = { "Jump", "Boost", "Handplant", "Tweak", "Method", "Mute",
                                                         "Stalefish", "Indy", "Punch left", "Punch right",
                                                         "Recover" };
static const char *const kProfileKeys[SSX3_PROFILE_COUNT] = { "xbox", "ps2", "custom" };
static const char *const kActionKeys[SSX3_ACT_COUNT] = { "jump", "boost", "handplant", "tweak", "method", "mute",
                                                         "stalefish", "indy", "punch_left", "punch_right",
                                                         "recover" };

void ssx3_controls_preset(int profile, int out[SSX3_ACT_COUNT])
{
    /* Xbox: the game's own input.map. PS2: grabs on the shoulders, the pairs that make ubers (method + mute,
     * stalefish + indy) on one side each (L1 + L2, R1 + R2); handplant Circle, tweak Square. Recover: none,
     * so boost's buttons (as the game has it). */
    static const int xbox[SSX3_ACT_COUNT] = { SSX3_BTN_A, SSX3_BTN_X, SSX3_BTN_LB | SSX3_BTN_RB, SSX3_BTN_LT,
                                              SSX3_BTN_X, SSX3_BTN_Y, SSX3_BTN_RT, SSX3_BTN_B, SSX3_BTN_LT, SSX3_BTN_RT, 0 };
    static const int ps2[SSX3_ACT_COUNT] = { SSX3_BTN_A, SSX3_BTN_X, SSX3_BTN_B, SSX3_BTN_X, SSX3_BTN_LB, SSX3_BTN_LT,
                                             SSX3_BTN_RB, SSX3_BTN_RT, SSX3_BTN_LT, SSX3_BTN_RT, 0 };
    int i;
    for (i = 0; i < SSX3_ACT_COUNT; i++)
        out[i] = profile == SSX3_PROFILE_XBOX ? xbox[i] : profile == SSX3_PROFILE_PS2 ? ps2[i] : 0;
}

/* ssx3.toml next to ssx3.exe: TOML (one "key = value" a line), as SSX 2012's
 * ssx.toml, so a launcher can edit it too. */
static void ini_path(char *out, size_t n)
{
    if (ssx3_exe_dir(out, n - 16))
        strcat(out, SSX3_SEP "ssx3.toml");
    else
        snprintf(out, n, "ssx3.toml");
}

void ssx3_settings_load(void)
{
    char path[1024];
    char line[256];
    FILE *f;
    size_t i;

    g_ssx3_settings.display_mode = NV2A_VK_DISPLAY_WINDOWED;
    g_ssx3_settings.render_scale = 2;
    g_ssx3_settings.antialiasing = NV2A_VK_AA_SMAA;
    g_ssx3_settings.anisotropy = 16;
    g_ssx3_settings.fps_counter = NV2A_VK_HUD_OFF;
    g_ssx3_settings.vsync = 1;
    g_ssx3_settings.volume = 100;
    g_ssx3_settings.vibration = 1;
    g_ssx3_settings.game_options = g_ssx3_settings.game_hud = -1;
    g_ssx3_settings.hd_textures = 1;
    g_ssx3_settings.lightning = 1;
    for (i = 0; i < SSX3_PROFILE_COUNT; i++)
        ssx3_controls_preset((int)i, g_ssx3_settings.binds[i]);

    ini_path(path, sizeof path);
    if (!(f = ssx3_fopen(path, "r")))
        return;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='), *end;
        if (!eq || line[0] == '#' || line[0] == '[')
            continue;
        for (end = eq; end > line && (end[-1] == ' ' || end[-1] == '\t'); end--)
            ;
        *end = 0;                                   /* the key, without the spaces before "=" */
        for (i = 0; i < sizeof kKeys / sizeof kKeys[0]; i++) {
            if (!strcmp(line, kKeys[i].key)) {
                long v = strtol(eq + 1, NULL, 10);
                if (v >= kKeys[i].lo && v <= kKeys[i].hi)
                    *kKeys[i].value = (int)v;
            }
        }
        if (!strncmp(line, "bind_", 5)) {               /* bind_<profile>_<action> = button bits */
            int p, a;
            char key[64];
            for (p = 0; p < SSX3_PROFILE_COUNT; p++)
                for (a = 0; a < SSX3_ACT_COUNT; a++) {
                    snprintf(key, sizeof key, "bind_%s_%s", kProfileKeys[p], kActionKeys[a]);
                    if (!strcmp(line, key))
                        g_ssx3_settings.binds[p][a] = (int)strtol(eq + 1, NULL, 10) & SSX3_BTN_ALL;
                }
        }
    }
    fclose(f);
    /* 1.0/1.1's PS2 grab buttons: the PS2 profile, once */
    if (g_ssx3_settings.controls_ps2) {
        g_ssx3_settings.controls_profile = SSX3_PROFILE_PS2;
        g_ssx3_settings.controls_ps2 = 0;
    }
    /* anisotropy is a power of two */
    if (g_ssx3_settings.anisotropy & (g_ssx3_settings.anisotropy - 1))
        g_ssx3_settings.anisotropy = 16;
}

void ssx3_settings_save(void)
{
    char path[1024], tmp[1024 + 8];
    FILE *f;
    size_t i;

    ini_path(path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (!(f = ssx3_fopen(tmp, "w")))
        return;
    fprintf(f, "# SSX 3 settings (F1 in the game). Changes there are saved here.\n");
    for (i = 0; i < sizeof kKeys / sizeof kKeys[0]; i++)
        fprintf(f, "%s = %d\n", kKeys[i].key, *kKeys[i].value);
    {
        int p, a;
        fprintf(f, "# F1 > Controls: buttons as bits (A 1, B 2, X 4, Y 8, LB 16, RB 32, LT 64, RT 128), added up\n");
        for (p = 0; p < SSX3_PROFILE_COUNT; p++)
            for (a = 0; a < SSX3_ACT_COUNT; a++)
                fprintf(f, "bind_%s_%s = %d\n", kProfileKeys[p], kActionKeys[a], g_ssx3_settings.binds[p][a]);
    }
    if (fclose(f) == 0)
        ssx3_replace(tmp, path);   /* never a half-written file */
}

void ssx3_settings_apply(int at_startup)
{
    const Ssx3Settings *s = &g_ssx3_settings;
    extern volatile int nv2a_vk_aniso;

    nv2a_vk_set_display_mode(s->display_mode);
    /* wide: gameplay frames get 4/3 more columns, so 16:9 keeps square pixels */
    nv2a_vk_set_render_scale((double)s->render_scale, s->widescreen);
    nv2a_vk_set_antialiasing(s->antialiasing);
    nv2a_vk_aniso = s->anisotropy;
    nv2a_vk_set_fps_hud(s->fps_counter);
    nv2a_vk_set_present_pace(60);     /* the game's frame clock: 60 a second, in whole ms */
    xa2_set_volume((float)s->volume / 100.0f);
    xbox_InputSetRumble(s->vibration);
    xbox_InputSetKeyboardPlayer(s->keyboard_player ? 1 : -1);
    ssx3_hdtex_apply();
    if (at_startup) {
        if (!getenv("RECOMP_VSYNC") && !s->vsync)
            ssx3_setenv("RECOMP_VSYNC", "0");
        /* frame interpolation: the renderer reads it when it makes the device */
        if (!getenv("RECOMP_INTERP") && s->interpolation)
            ssx3_setenv("RECOMP_INTERP", "1");
        /* Widescreen as the console's dashboard setting: the game draws its
         * 3D view for 16:9 and the window is 16:9. Menus and the HUD are 4:3
         * art, stretched as on a widescreen TV; movies are pillarboxed.
         * 2: the screen's own aspect (ultrawide), the 3D view widened to it
         * (ssx3_screen_mode). */
        if (s->widescreen && !getenv("RECOMP_VIDEO_WIDESCREEN") && !getenv("RECOMP_WIDESCREEN")) {
            ssx3_setenv("RECOMP_VIDEO_WIDESCREEN", "1");
            ssx3_setenv("RECOMP_WIDESCREEN", s->widescreen == 2 ? "screen" : "16:9");
        }
        if (s->win_w > 0 && s->win_h > 0)
            nv2a_vk_set_window_rect(s->win_x, s->win_y, s->win_w, s->win_h);
    }
}
