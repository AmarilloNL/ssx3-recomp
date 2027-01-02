// ssx3_menu.cpp - in-game settings menu (F1 / Back + Start), drawn with Dear ImGui
// over the renderer's picture through its overlay hook (nv2a_vk_set_overlay).
//
// Every control changes a setting in ssx3_settings and saves ssx3.toml at once, so
// the next launch starts the same way. Most apply at the next frame; the ones the
// renderer reads when its window opens say so in the footer.

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>

#ifdef _WIN32
#include <windows.h>
#endif

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>

#include "imgui.h"
#include "imgui_internal.h"   // ShadeVertsLinearColorGradientKeepAlpha: the rounded panel's gradient
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"

extern "C" {
#include "nv2a_vk.h"
#include "ssx3_settings.h"
#include "ssx3_menu.h"
void xbox_InputSetBlocked(int blocked);
void xbox_InputKeysClear(void);
void xbox_SetPresentWide(int wide);
extern volatile long g_ssx3_movie_frames;   // recomp_manual.c
extern volatile long g_ssx3_race_frames;    // recomp_manual.c
extern volatile uint32_t g_ssx3_players;    // recomp_manual.c
extern volatile long g_ssx3_hud2d_moves;    // recomp_manual.c
extern volatile long g_ssx3_hud2d_draws;    // recomp_manual.c
void ssx3_screen_view(int race);
double xbox_video_aspect(void);
extern volatile long g_ssx3_snap_req;       // main.c: SSX3_SNAP=1, F9 saves the game's memory

// The menu's font, compiled in (CMakeLists.txt, from third_party/fonts).
extern const unsigned char g_font_nunito_SemiBold[], g_font_nunito_ExtraBold[];
extern const unsigned int g_font_nunito_SemiBold_size, g_font_nunito_ExtraBold_size;
}

namespace {

struct Choice {
    const char *label;
    int value;
};

const Choice kDisplayModes[] = {{"Windowed", NV2A_VK_DISPLAY_WINDOWED},
                                {"Borderless fullscreen", NV2A_VK_DISPLAY_BORDERLESS},
                                {"Fullscreen (exclusive)", NV2A_VK_DISPLAY_FULLSCREEN}};
const Choice kAspect[] = {{"4:3  (original)", 0}, {"16:9  widescreen", 1}, {"Fit the screen  (ultrawide)", 2}};
const Choice kFpsCounter[] = {{"Off", NV2A_VK_HUD_OFF},
                              {"Frame rate", NV2A_VK_HUD_FPS},
                              {"Frame rate + frame time", NV2A_VK_HUD_BOTH},
                              {"Frame time", NV2A_VK_HUD_MS}};
const Choice kScales[] = {{"1x  640 x 480  (original)", 1},
                          {"2x  1280 x 960  (recommended)", 2},
                          {"3x  1920 x 1440", 3},
                          {"4x  2560 x 1920", 4}};
const Choice kAntiAliasing[] = {{"Off", NV2A_VK_AA_OFF},
                                {"FXAA  (soft, fastest)", NV2A_VK_AA_FXAA},
                                {"SMAA  (sharp, recommended)", NV2A_VK_AA_SMAA},
                                {"MSAA 2x", NV2A_VK_AA_MSAA2},
                                {"MSAA 4x", NV2A_VK_AA_MSAA4}};
const Choice kAniso[] = {{"Off", 1}, {"2x", 2}, {"4x", 4}, {"8x", 8}, {"16x  (recommended)", 16}};

// The look follows the game's own menus: an icy page of white cards beside a deep blue
// sidebar, burnt orange for what is chosen, switched on or in focus, dashed rules, and the
// angular orange frame round the bottom-left corner. Shapes, colours and the Nunito font
// only; nothing of the game's own art. Text contrast 4.5:1 or better.
const ImVec4 kSkyTL(0.63f, 0.80f, 0.92f, 1.0f), kSkyBR(0.90f, 0.95f, 0.99f, 1.0f);
const ImVec4 kSideT(0.16f, 0.36f, 0.56f, 1.0f), kSideB(0.07f, 0.18f, 0.32f, 1.0f);
const ImVec4 kBand(0.93f, 0.43f, 0.08f, 1.0f);       // the orange frame
const ImVec4 kBar(0.72f, 0.28f, 0.04f, 1.0f);        // chosen, on, in focus
const ImVec4 kBurnt(0.60f, 0.22f, 0.02f, 1.0f);      // orange text on the light page
const ImVec4 kInk(0.07f, 0.14f, 0.24f, 1.0f);
const ImVec4 kInkDim(0.13f, 0.22f, 0.32f, 1.0f);
const ImVec4 kDash(0.30f, 0.37f, 0.45f, 0.85f);
const ImVec4 kSlate(0.22f, 0.38f, 0.54f, 1.0f);
const ImVec4 kIce(0.80f, 0.90f, 0.98f, 1.0f);        // the sidebar's quieter text
const ImVec4 kWhite(1.0f, 1.0f, 1.0f, 1.0f);
const ImVec4 kPadA(0.16f, 0.47f, 0.10f, 1.0f);
const ImVec4 kPadB(0.82f, 0.16f, 0.12f, 1.0f);
const ImVec4 kPadY(0.95f, 0.74f, 0.10f, 1.0f);
const ImVec4 kPadX(0.16f, 0.42f, 0.82f, 1.0f);

// Sizes for a 1440p screen, scaled to the window's height.
constexpr float kDesignHeight = 1440.0f;
constexpr float kTitleSize = 54.0f;
constexpr float kRowSize = 32.0f;
constexpr float kHelpSize = 26.0f;
constexpr float kSmallSize = 24.0f;
constexpr float kControlH = 54.0f;

ImFont *g_font;    // Nunito SemiBold
ImFont *g_bold;    // Nunito ExtraBold: titles, headings, buttons of the pad
VkFormat g_format;
bool g_ready;
bool g_open;
int g_tab;
int g_sel[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // the control in focus on each tab (g_page)
struct Item;
const Item *g_drop;   // the setting whose list of values is open, or null
int g_listen = -1; // the action whose box waits for buttons (F1 > Controls), or -1
bool g_confirm;    // "Quit SSX 3?" is up
int g_confirm_sel; // 0 quit (restart), 1 cancel
bool g_confirm_restart;   // the dialog asks to restart, not to quit
bool g_restart_needed;
void (*g_quit)(void);
void (*g_restart)(void);
SDL_Gamepad *g_pad;
bool g_chord_held;
bool g_release_wait;   // the menu just closed: keep the pad until its buttons are up
unsigned g_rect_gen;
uint64_t g_rect_due;

float UiScale() {
    return std::clamp(ImGui::GetIO().DisplaySize.y / kDesignHeight, 0.6f, 2.0f);   // 0.6: readable at 720p
}

void SetOpen(bool open) {
    if (open == g_open) return;
    g_open = open;
    g_confirm = false;
    g_drop = nullptr;
    g_listen = -1;
    g_release_wait = !open;   // see PollChord
    // ImGui sees events only while the menu is open: a key let go while it was
    // closed would still be down to it.
    if (open && g_ready) ImGui::GetIO().ClearInputKeys();
    // While the menu is open the game must not see the keys and pad that drive it.
    xbox_InputSetBlocked(open ? 1 : 0);
    xbox_InputKeysClear();
}

// The settings read only when the game starts, as it started with them.
int g_vsync_start = -1, g_widescreen_start = -1, g_interp_start = -1, g_hdtex_start = -1;
int g_binds_start[SSX3_ACT_COUNT];   // the buttons the game started with (F1 > Controls)

void Changed() {
    ssx3_settings_apply(0);
    ssx3_settings_save();
    g_restart_needed = g_ssx3_settings.vsync != g_vsync_start ||
                       g_ssx3_settings.widescreen != g_widescreen_start ||
                       g_ssx3_settings.interpolation != g_interp_start ||
                       g_ssx3_settings.hd_textures != g_hdtex_start ||
                       memcmp(g_ssx3_settings.binds[g_ssx3_settings.controls_profile], g_binds_start,
                              sizeof g_binds_start) != 0;
}

ImU32 Col(const ImVec4 &c, float alpha = 1.0f) {
    return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

// ---- the settings, as lists ------------------------------------------------

const Choice kOffOn[] = {{"Off", 0}, {"On", 1}};
const Choice kProfiles[] = {{"Xbox", SSX3_PROFILE_XBOX}, {"PS2", SSX3_PROFILE_PS2}, {"Custom", SSX3_PROFILE_CUSTOM}};
const Choice kPlayers[] = {{"Player 1", 0}, {"Player 2", 1}};
bool ScaleFits(int k) { return nv2a_vk_render_scale_fits((double)k, 0) != 0; }
bool AaFits(int m) { return nv2a_vk_antialiasing_fits(m) != 0; }

// One setting: a switch (kOffOn), a choice among values, or the volume (0-100 in fives).
struct Item {
    const char *label;
    const char *help;
    int *value;
    const Choice *choices;   // null: the volume
    int count;
    bool (*fits)(int);       // false: a value this PC can't use, skipped
    const char *card;        // the title of the card that starts here, or null
};
template <size_t N>
Item Pick(const char *label, const char *help, int *value, const Choice (&c)[N], bool (*fits)(int) = nullptr) {
    return Item{label, help, value, c, int(N), fits, nullptr};
}
Item Card(const char *title, Item it) {
    it.card = title;
    return it;
}

struct Tab {
    const char *name;
    Item items[12];
    int count;
};

Ssx3Settings &S() { return g_ssx3_settings; }
const Tab *Tabs(int *n) {
    static const Tab tabs[] = {
        {"Display",
         {Card("SCREEN", Pick("Display mode", "Borderless fills the screen without changing its mode.",
                              &S().display_mode, kDisplayModes)),
          Pick("Aspect ratio",
               "16:9 draws the slopes wide, as on a widescreen TV (menus are stretched). Fit the screen "
               "widens the view to your screen's shape, 21:9 and 32:9 too. Movies stay 4:3. "
               "Applies after a restart.",
               &S().widescreen, kAspect),
          Pick("VSync", "Waits for the screen's refresh: no tearing. Applies after a restart.", &S().vsync, kOffOn),
          Card("FRAME RATE", Pick("Frame interpolation",
                                  "A frame between each two the game makes, for 100 Hz+ screens. Applies after a "
                                  "restart.",
                                  &S().interpolation, kOffOn)),
          Pick("FPS counter", "Shown in the top-left corner.", &S().fps_counter, kFpsCounter),
          Card("START", Pick("Skip logos", "Starts without the EA and THX logo movies. Takes effect the next time "
                             "the game starts.", &S().skip_intro, kOffOn))},
         6},
        {"Graphics",
         {Card("PICTURE", Pick("Resolution", "How many pixels the game is drawn with. Sizes too big for this GPU are "
                               "greyed out.", &S().render_scale, kScales, ScaleFits)),
          Pick("Anti-aliasing", "Smooths jagged edges.", &S().antialiasing, kAntiAliasing, AaFits),
          Pick("Texture filtering", "Sharper snow and tracks at an angle. Costs next to nothing.", &S().anisotropy,
               kAniso),
          Card("TEXTURES", Pick("HD textures",
                                "Draws texture packs put in the textures folder, next to your saves "
                                "(userdata\\textures). PCSX2 packs of the PS2 release work too. Applies after a "
                                "restart.",
                                &S().hd_textures, kOffOn)),
          Pick("Dump textures",
               "For making packs: every texture the game shows is saved once as a PNG in textures-dump, next "
               "to your saves, named the way a pack needs it.",
               &S().dump_textures, kOffOn),
          Card("WEATHER", Pick("Lightning", "The flashes and thunder of the stormy levels. Back On: from the next "
                               "level.", &S().lightning, kOffOn))},
         6},
        {"Audio",
         {Item{"Volume", "All of the game's sound and music.", &S().volume, nullptr, 0, nullptr, "SOUND"}},
         1},
        {"Controls",   // its buttons too: DrawControls
         {Pick("Profile",
               "Xbox: the game's own buttons. PS2: the grabs on the shoulders (L1 LB, L2 LT, R1 RB, R2 RT). "
               "Custom: empty, yours to fill. All three can be changed.",
               &S().controls_profile, kProfiles),
          Pick("Vibration", "The controller rumbles when the game asks for it.", &S().vibration, kOffOn),
          Pick("Keyboard",
               "Player 1: the keyboard and controller 1 both play player 1. Player 2: the keyboard is player 2 "
               "(two players with one controller); player 1 then needs a controller.",
               &S().keyboard_player, kPlayers)},
         3},
        {"Cheats",
         {Card("RIDING", Pick("Unlimited boost",
                              "The boost never runs out: the game's own My Rules option, on in every event.",
                              &S().cheat_boost, kOffOn)),
          Pick("No knockdowns", "Nobody can be knocked down: not you, not the other riders.",
               &S().cheat_no_knockdowns, kOffOn),
          Pick("Head start", "You set off before the other riders, as the game's biggest head start.",
               &S().cheat_head_start, kOffOn),
          Pick("Fast recovery", "You get back up quicker after a fall.", &S().cheat_fast_recovery, kOffOn),
          Pick("Super AI", "Not a help: the other riders race at the game's hardest level.", &S().cheat_super_ai,
               kOffOn),
          Card("TRICKS", Pick("Max uber", "UBER filled from the start: the next level of ubertricks is always open.",
                              &S().cheat_uber, kOffOn)),
          Pick("Max super uber", "SUPER filled and kept full: the extra boost never runs out.",
               &S().cheat_super_uber, kOffOn),
          Pick("Always trick boost",
               "As if you just took a Trick Boost pickup, in every event: Super Pipe and Slopestyle too. Off: "
               "gone at once.",
               &S().cheat_trick_boost, kOffOn),
          Card("RIDERS AND UNLOCKS",
               Pick("Max stats",
                    "Every rider's seven stats at the top, as if bought in the Lodge. Saved with your profile: "
                    "they stay after turning this off.",
                    &S().cheat_stats, kOffOn)),
          Pick("All gear",
               "Every rider owns every board and piece of clothing: pick them in Equip Gear. Saved with your "
               "profile: they stay after turning this off.",
               &S().cheat_gear, kOffOn),
          Pick("Infinite money", "Every rider has $999,999, topped up as you spend it.", &S().cheat_money, kOffOn),
          Pick("Unlock all",
               "The game's own cheat codes: all secret riders, all peaks, music, trading cards, artwork and "
               "videos. Saved with your profile like any unlock, so they stay after turning this off.",
               &S().cheat_unlock, kOffOn)},
         12},
        {"Keyboard", {}, 0},   // DrawKeys
    };
    *n = int(std::size(tabs));
    return tabs;
}

int IndexOf(const Item &it) {
    for (int i = 0; i < it.count; ++i)
        if (it.choices[i].value == *it.value) return i;
    return -1;
}

// The next usable value from index i that way (dir -1 or +1); wrap: past the end to the start.
int Step(const Item &it, int i, int dir, bool wrap) {
    if (i < 0) i = 0;
    for (int k = 1; k < it.count; ++k) {
        int j = i + dir * k;
        if (wrap) j = (j % it.count + it.count) % it.count;
        else if (j < 0 || j >= it.count) return -1;
        if (!it.fits || it.fits(it.choices[j].value)) return j;
    }
    return -1;
}

void Set(const Item &it, int j) {
    if (it.choices[j].value == *it.value) return;
    *it.value = it.choices[j].value;
    Changed();
}

void Change(const Item &it, int dir, bool wrap) {
    if (!it.choices) {
        int v = std::clamp(*it.value + dir * 5, 0, 100);
        if (wrap && *it.value == 100 && dir > 0) v = 0;
        if (v != *it.value) { *it.value = v; Changed(); }
        return;
    }
    int j = Step(it, IndexOf(it), dir, wrap);
    if (j >= 0) Set(it, j);
}

// ---- drawing ---------------------------------------------------------------

ImVec2 Measure(ImFont *f, float size, const char *t, float wrap = 0.0f) {
    return f->CalcTextSizeA(size, FLT_MAX, wrap, t);
}
void Text(ImDrawList *dl, ImFont *f, float size, ImVec2 at, const ImVec4 &c, const char *t, float wrap = 0.0f) {
    dl->AddText(f, size, at, Col(c), t, nullptr, wrap);
}
// Text in the middle of a-b.
void Centred(ImDrawList *dl, ImFont *f, float size, ImVec2 a, ImVec2 b, const ImVec4 &c, const char *t) {
    const ImVec2 ts = Measure(f, size, t);
    Text(dl, f, size, ImVec2((a.x + b.x - ts.x) * 0.5f, (a.y + b.y - ts.y) * 0.5f), c, t);
}
void Shaded(ImDrawList *dl, ImVec2 a, ImVec2 b, const ImVec4 &from, const ImVec4 &to, float round, ImDrawFlags corners,
            ImVec2 dir) {
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, Col(kWhite), round, corners);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a,
                                                  ImVec2(a.x + (b.x - a.x) * dir.x, a.y + (b.y - a.y) * dir.y),
                                                  Col(from), Col(to));
}

void Dashed(ImDrawList *dl, float x0, float x1, float y, float s) {
    y = std::floor(y);   // on whole pixels: every rule as thick
    const float th = std::max(1.0f, std::round(2.0f * s));
    for (float x = x0; x < x1; x += 16.0f * s)
        dl->AddRectFilled(ImVec2(x, y), ImVec2(std::min(x + 10.0f * s, x1), y + th), Col(kDash));
}

// The orange frame round the bottom-left corner: up the side to a slanted end, along the
// bottom in two pieces to a long point.
void Band(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float s) {
    const float th = 12.0f * s, r = 22.0f * s, w = p1.x - p0.x, top = p0.y + (p1.y - p0.y) * 0.58f;
    const float cut = p0.x + w * 0.34f, end = p0.x + w * 0.58f, y0 = p1.y - th, y1 = p1.y;
    const ImU32 c = Col(kBand);
    dl->AddQuadFilled(ImVec2(p0.x, top), ImVec2(p0.x + th, top + th * 1.8f), ImVec2(p0.x + th, y1 - r + 1.0f), ImVec2(p0.x, y1 - r + 1.0f), c);   // (a pixel over the corner: no seam)
    dl->PathArcTo(ImVec2(p0.x + r, y1 - r), r - th * 0.5f, 3.14159265f, 3.14159265f * 0.5f);
    dl->PathStroke(c, 0, th);
    dl->AddQuadFilled(ImVec2(p0.x + r - 1.0f, y0), ImVec2(cut + th, y0), ImVec2(cut, y1), ImVec2(p0.x + r - 1.0f, y1), c);
    dl->AddQuadFilled(ImVec2(cut + th * 1.8f, y0), ImVec2(end, y0), ImVec2(end - th * 2.0f, y1), ImVec2(cut + th * 0.8f, y1), c);
    dl->AddTriangleFilled(ImVec2(end - th * 3.0f, y0), ImVec2(end + th * 7.0f, y0 - th * 0.6f), ImVec2(end - th * 2.0f, y1), c);
}

// The line icons, one per page (Tabs order), in a square of side 2r around c.
void Glyph(ImDrawList *d, int page, ImVec2 c, float r, ImU32 col, float t) {
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    switch (page) {
    case 0:   // Display: a screen on a stand
        d->AddRect(P(-0.95f, -0.8f), P(0.95f, 0.45f), col, 0.15f * r, 0, t);
        d->AddLine(P(0.0f, 0.45f), P(0.0f, 0.82f), col, t);
        d->AddLine(P(-0.45f, 0.85f), P(0.45f, 0.85f), col, t);
        break;
    case 1: {   // Graphics (and the logo tile): peaks and a sun
        const ImVec2 p[] = {P(-1.0f, 0.75f), P(-0.3f, -0.6f), P(0.1f, 0.15f), P(0.4f, -0.2f), P(1.0f, 0.75f)};
        d->AddPolyline(p, 5, col, ImDrawFlags_Closed, t);
        d->AddCircle(P(0.58f, -0.65f), 0.19f * r, col, 0, t);
        break;
    }
    case 2: {   // Audio: a speaker and two waves
        const ImVec2 p[] = {P(-0.9f, -0.3f), P(-0.5f, -0.3f), P(-0.05f, -0.75f), P(-0.05f, 0.75f), P(-0.5f, 0.3f), P(-0.9f, 0.3f)};
        d->AddPolyline(p, 6, col, ImDrawFlags_Closed, t);
        for (float k : {0.42f, 0.82f}) {
            d->PathArcTo(P(0.05f, 0.0f), k * r, -0.9f, 0.9f);
            d->PathStroke(col, 0, t);
        }
        break;
    }
    case 3:   // Controls: a pad
        d->AddRect(P(-1.0f, -0.55f), P(1.0f, 0.6f), col, 0.5f * r, 0, t);
        d->AddLine(P(-0.5f, -0.2f), P(-0.5f, 0.25f), col, t);
        d->AddLine(P(-0.72f, 0.02f), P(-0.28f, 0.02f), col, t);
        d->AddCircleFilled(P(0.38f, -0.1f), 0.12f * r, col);
        d->AddCircleFilled(P(0.62f, 0.15f), 0.12f * r, col);
        break;
    case 4: {   // Cheats: a star
        ImVec2 p[10];
        for (int i = 0; i < 10; ++i) {
            const float a = 3.14159265f * (float(i) / 5.0f - 0.5f), k = i % 2 ? 0.42f : 1.0f;
            p[i] = P(k * std::cos(a), k * std::sin(a) + 0.08f);
        }
        d->AddPolyline(p, 10, col, ImDrawFlags_Closed, t);
        break;
    }
    default:   // Keyboard: keys and a space bar
        d->AddRect(P(-1.0f, -0.6f), P(1.0f, 0.65f), col, 0.2f * r, 0, t);
        for (float x : {-0.6f, -0.2f, 0.2f, 0.6f}) d->AddCircleFilled(P(x, -0.18f), 0.1f * r, col);
        d->AddLine(P(-0.5f, 0.28f), P(0.5f, 0.28f), col, t);
        break;
    }
}

// A controller's round face button (0-3: A B X Y), centred on c.
void Face(ImDrawList *dl, int i, ImVec2 c, float r, float s) {
    static const ImVec4 *const col[4] = {&kPadA, &kPadB, &kPadX, &kPadY};
    static const char *const letter[4] = {"A", "B", "X", "Y"};
    dl->AddCircleFilled(c, r, Col(*col[i]));
    dl->AddCircle(c, r, Col(kWhite, 0.85f), 0, 1.5f * s);
    Centred(dl, g_bold, r * 1.25f, c, c, i == 3 ? kInk : kWhite, letter[i]);
}

bool Hover(ImVec2 a, ImVec2 b) { return ImGui::IsMouseHoveringRect(a, b); }
bool MouseMoved() {
    const ImVec2 d = ImGui::GetIO().MouseDelta;
    return d.x != 0.0f || d.y != 0.0f;
}
bool Pressed(ImGuiKey a, ImGuiKey b = ImGuiKey_None, ImGuiKey c = ImGuiKey_None) {
    return ImGui::IsKeyPressed(a, true) || (b != ImGuiKey_None && ImGui::IsKeyPressed(b, true)) ||
           (c != ImGuiKey_None && ImGui::IsKeyPressed(c, true));
}

// ---- the page: cards of rows, one control a row ----------------------------
//
// The controls of a frame are numbered as they are drawn: the page's rows from the top, then
// the footer's buttons, then Close. g_sel[g_tab] is the one in focus.

struct Page {
    ImDrawList *dl;
    float s;
    float x0, x1, y;         // the cards' sides; where the next row goes
    float card_top;
    int count;               // controls so far
    bool input;              // no dialog, no open list, no box that waits for a button
    bool up, down, left, right, accept, back;   // this frame's keys
    bool reveal;             // keys moved the focus: scroll to it
} g_page;
constexpr float kCardPad = 26.0f;

// The next control, a-b: whether it is in focus, and pressed (a click, or A / Enter in focus).
struct Hit { bool on, press; };
Hit Control(ImVec2 a, ImVec2 b) {
    int &sel = g_sel[g_tab];
    const int i = g_page.count++;
    const bool hot = g_page.input && Hover(a, b), click = hot && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (click || (hot && MouseMoved())) sel = i;
    return Hit{sel == i, click || (g_page.input && g_page.accept && sel == i)};
}

// The focus ring, outside the control's edge.
void Ring(ImDrawList *dl, ImVec2 a, ImVec2 b, float round, float s) {
    const float o = 6.0f * s;
    dl->AddRect(ImVec2(a.x - o, a.y - o), ImVec2(b.x + o, b.y + o), Col(kBar), round + o, 0, 4.0f * s);
}

void CardBegin(const char *title) {
    Page &p = g_page;
    p.dl->ChannelsSplit(2);
    p.dl->ChannelsSetCurrent(1);   // the rows; the card goes behind them once its height is known
    p.card_top = p.y;
    const float x = p.x0 + kCardPad * p.s, size = kSmallSize * p.s;
    p.y += 20.0f * p.s;
    Text(p.dl, g_bold, size, ImVec2(x, p.y), kBurnt, title);
    Dashed(p.dl, x + Measure(g_bold, size, title).x + 16.0f * p.s, p.x1 - kCardPad * p.s, p.y + size * 0.55f, p.s);
    p.y += size + 26.0f * p.s;
}
void CardEnd() {
    Page &p = g_page;
    p.y += 4.0f * p.s;
    p.dl->ChannelsSetCurrent(0);
    const ImVec2 a(p.x0, p.card_top), b(p.x1, p.y);
    p.dl->AddRectFilled(a, b, Col(kWhite, 0.62f), 18.0f * p.s);
    p.dl->AddRect(a, b, Col(kSlate, 0.45f), 18.0f * p.s, 0, 1.5f * p.s);
    p.dl->ChannelsMerge();
    p.y += 18.0f * p.s;
}

// Small text the width of the card.
void Note(const char *t) {
    Page &p = g_page;
    const float x = p.x0 + kCardPad * p.s, w = p.x1 - kCardPad * p.s - x;
    Text(p.dl, g_font, kHelpSize * p.s, ImVec2(x, p.y), kInkDim, t, w);
    p.y += Measure(g_font, kHelpSize * p.s, t, w).y + 20.0f * p.s;
}

// A row: its name with the explanation under it on the left, the control (w wide, 0: the whole
// column) on the right, its place in *a, *b.
Hit Row(const char *label, const char *help, float w, ImVec2 *a, ImVec2 *b) {
    Page &p = g_page;
    const float s = p.s, x = p.x0 + kCardPad * s, right = p.x1 - kCardPad * s, mid = x + (right - x) * 0.52f;
    const float h = kControlH * s, wrap = mid - x - 30.0f * s, top = p.y;
    *a = ImVec2(mid, top);
    *b = ImVec2(w > 0.0f ? mid + w : right, top + h);
    const Hit hit = Control(*a, *b);
    const ImVec2 ls = Measure(g_font, kRowSize * s, label);
    float bottom = top + h;
    if (help) bottom = std::max(bottom, top + h * 0.5f + ls.y * 0.5f + 4.0f * s + Measure(g_font, kHelpSize * s, help, wrap).y);
    if (hit.on)
        p.dl->AddRectFilled(ImVec2(x - 14.0f * s, top - 9.0f * s), ImVec2(right + 14.0f * s, bottom + 9.0f * s),
                            Col(kWhite, 0.75f), 14.0f * s);
    Text(p.dl, g_font, kRowSize * s, ImVec2(x, top + (h - ls.y) * 0.5f), kInk, label);
    if (help) Text(p.dl, g_font, kHelpSize * s, ImVec2(x, top + (h + ls.y) * 0.5f + 4.0f * s), kInkDim, help, wrap);
    if (hit.on && p.reveal) {
        // The first row of a card brings the card's title along.
        const float from = top - (top - p.card_top < 140.0f * s ? top - p.card_top + 8.0f * s : 20.0f * s), to = bottom + 24.0f * s;
        const float y0 = ImGui::GetWindowPos().y, y1 = y0 + ImGui::GetWindowHeight();
        if (from < y0) ImGui::SetScrollY(ImGui::GetScrollY() + from - y0);
        else if (to > y1) ImGui::SetScrollY(ImGui::GetScrollY() + to - y1);
    }
    p.y = bottom + 26.0f * s;
    return hit;
}

void Field(ImVec2 a, ImVec2 b, bool on) {
    const float s = g_page.s, r = 12.0f * s;
    g_page.dl->AddRectFilled(a, b, Col(kWhite), r);
    g_page.dl->AddRect(a, b, Col(kSlate), r, 0, 1.5f * s);
    if (on) Ring(g_page.dl, a, b, r, s);
}

// A button drawn at a-b; face: the pad's button for it (0-3), shown when there is a pad, or -1.
constexpr float kButtonPad = 22.0f;
float ButtonWidth(const char *label, int face, float s) {
    return Measure(g_font, kRowSize * s, label).x + (2.0f * kButtonPad + (face >= 0 && g_pad ? 42.0f : 0.0f)) * s;
}
void Button(ImDrawList *dl, ImVec2 a, ImVec2 b, const char *label, int face, bool primary, bool on, float s) {
    const float r = 12.0f * s;
    dl->AddRectFilled(a, b, primary ? Col(kBar) : Col(kWhite, on ? 1.0f : 0.75f), r);
    if (!primary) dl->AddRect(a, b, Col(kSlate), r, 0, 1.5f * s);
    if (on) Ring(dl, a, b, r, s);
    if (face >= 0 && g_pad) {
        Face(dl, face, ImVec2(a.x + (kButtonPad + 15.0f) * s, (a.y + b.y) * 0.5f), 16.0f * s, s);
        a.x += 42.0f * s;
    }
    Centred(dl, g_font, kRowSize * s, a, b, primary ? kWhite : kInk, label);
}

// The open list of a setting (g_drop): its values, over everything.
int g_drop_sel;
ImVec2 g_drop_a, g_drop_b;   // the setting's field

void DrawDrop(ImVec2 wp, ImVec2 we, float s, bool input) {
    const Item &it = *g_drop;
    const float rh = kControlH * s, pad = 8.0f * s, h = rh * float(it.count) + 2.0f * pad;
    ImVec2 a(g_drop_a.x, g_drop_b.y + 8.0f * s);
    if (a.y + h > we.y - pad) a.y = std::max(wp.y + pad, g_drop_a.y - 8.0f * s - h);
    const ImVec2 b(g_drop_b.x, a.y + h);
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(a.x + 4.0f * s, a.y + 6.0f * s), ImVec2(b.x + 4.0f * s, b.y + 6.0f * s), Col(kInk, 0.35f), 14.0f * s);
    dl->AddRectFilled(a, b, Col(kWhite), 14.0f * s);
    dl->AddRect(a, b, Col(kSlate), 14.0f * s, 0, 2.0f * s);
    int pick = -1;
    for (int i = 0; i < it.count; ++i) {
        const ImVec2 ra(a.x + pad, a.y + pad + rh * float(i)), rb(b.x - pad, ra.y + rh);
        const bool fits = !it.fits || it.fits(it.choices[i].value), hot = input && fits && Hover(ra, rb);
        if (hot && MouseMoved()) g_drop_sel = i;
        if (hot && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) pick = i;
        const bool on = g_drop_sel == i;
        if (on) dl->AddRectFilled(ra, rb, Col(kBar), 10.0f * s);
        const float cy = (ra.y + rb.y) * 0.5f, cx = ra.x + 20.0f * s;
        if (it.choices[i].value == *it.value) dl->AddCircleFilled(ImVec2(cx, cy), 6.0f * s, Col(on ? kWhite : kBar));
        Text(dl, g_font, kRowSize * s, ImVec2(cx + 20.0f * s, cy - Measure(g_font, kRowSize * s, "A").y * 0.5f),
             on ? kWhite : fits ? kInk : ImVec4(kInk.x, kInk.y, kInk.z, 0.45f), it.choices[i].label);
    }
    if (!input) return;
    const int dir = Pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown) -
                    Pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp);
    if (dir) {
        const int j = Step(it, g_drop_sel, dir, true);
        if (j >= 0) g_drop_sel = j;
    }
    if (g_page.accept) pick = g_drop_sel;
    if (pick >= 0) Set(it, pick);
    if (pick >= 0 || g_page.back || (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !Hover(a, b))) g_drop = nullptr;
}

// One setting: a switch (off / on), a list (values), or the volume.
void Setting(const Item &it) {
    Page &p = g_page;
    ImDrawList *dl = p.dl;
    const float s = p.s, h = kControlH * s;
    ImVec2 a, b;
    const bool is_switch = it.choices == kOffOn;
    const Hit hit = Row(it.label, it.help, is_switch ? 88.0f * s : 0.0f, &a, &b);
    if (hit.on && p.input && (p.left || p.right)) Change(it, p.left ? -1 : +1, false);
    if (is_switch) {
        if (hit.press) Change(it, +1, true);
        const bool lit = *it.value != 0;
        a.y += 4.0f * s;
        b.y -= 4.0f * s;
        const float r = (b.y - a.y) * 0.5f;
        dl->AddRectFilled(a, b, lit ? Col(kBar) : Col(kWhite), r);
        if (!lit) dl->AddRect(a, b, Col(kSlate), r, 0, 2.5f * s);
        dl->AddCircleFilled(ImVec2(lit ? b.x - r : a.x + r, a.y + r), r - 7.0f * s, Col(lit ? kWhite : kSlate));
        if (hit.on) Ring(dl, a, b, r, s);
    } else if (it.choices) {
        if (hit.press) {
            g_drop = &it;
            g_drop_sel = std::max(0, IndexOf(it));
            g_drop_a = a;
            g_drop_b = b;
        }
        Field(a, b, hit.on);
        const int i = IndexOf(it);
        const float size = kRowSize * s, bx = b.x - h, cy = a.y + h * 0.5f;
        if (i >= 0) Text(dl, g_font, size, ImVec2(a.x + 18.0f * s, cy - Measure(g_font, size, "A").y * 0.5f), kInk, it.choices[i].label);
        dl->AddRectFilled(ImVec2(bx, a.y), b, Col(kSlate), 12.0f * s, ImDrawFlags_RoundCornersRight);
        dl->AddTriangleFilled(ImVec2(bx + h * 0.32f, cy - h * 0.12f), ImVec2(bx + h * 0.68f, cy - h * 0.12f),
                              ImVec2(bx + h * 0.5f, cy + h * 0.16f), Col(kWhite));
    } else {
        // the volume as the game shows a rider's stats: a row of cells, then the number
        static bool drag;
        const float nw = Measure(g_font, kRowSize * s, "100%").x + 34.0f * s, x0 = a.x + 12.0f * s, x1 = b.x - nw;
        if (hit.press && !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) Change(it, +1, true);
        else if (hit.press) drag = true;
        drag = drag && p.input && ImGui::IsMouseDown(ImGuiMouseButton_Left);
        if (drag) {
            const int v = std::clamp(int(std::lround((ImGui::GetIO().MousePos.x - x0) / (x1 - x0) * 20.0f)) * 5, 0, 100);
            if (v != *it.value) { *it.value = v; Changed(); }
        }
        Field(a, b, hit.on);
        const float cw = (x1 - x0) / 10.0f;
        for (int k = 0; k < 10; ++k) {
            const ImVec2 ca(x0 + float(k) * cw + 2.0f * s, a.y + 13.0f * s), cb(x0 + float(k + 1) * cw - 2.0f * s, b.y - 13.0f * s);
            const float fill = std::clamp(float(*it.value) / 10.0f - float(k), 0.0f, 1.0f);
            if (fill > 0.0f) dl->AddRectFilled(ca, ImVec2(ca.x + (cb.x - ca.x) * fill, cb.y), Col(kBar));
            dl->AddRect(ca, cb, Col(fill > 0.0f ? kBar : kSlate), 0.0f, 0, 2.0f * s);
        }
        char num[8];
        snprintf(num, sizeof num, "%d%%", *it.value);
        const ImVec2 ns = Measure(g_font, kRowSize * s, num);
        Text(dl, g_font, kRowSize * s, ImVec2(b.x - 16.0f * s - ns.x, a.y + (h - ns.y) * 0.5f), kInk, num);
    }
}

// The keyboard page: the toolkit's key map (input/keyboard.c) in three cards, the keys and the
// controller part they stand for, two a line.
struct KeyLine {
    const char *keys, *pad;
};
struct KeyGroup {
    const char *title;
    KeyLine lines[6];
    int count;
};
const KeyGroup kKeyGroups[] = {
    {"STICKS",
     {{"W  A  S  D", "Left stick"},
      {"Keypad 8 4 2 6", "Left stick"},
      {"I  J  K  L", "Right stick"},
      {"Shift", "Left stick click"},
      {"Ctrl", "Right stick click"}},
     5},
    {"BUTTONS",
     {{"Z", "A"}, {"X", "B"}, {"C", "X"}, {"V", "Y"}, {"Enter", "Start"}, {"Backspace", "Back"}},
     6},
    {"SHOULDERS AND D-PAD",
     {{"Q", "White"}, {"E", "Black"}, {"1", "Left trigger"}, {"3", "Right trigger"}, {"Arrow keys", "D-pad"}},
     5},
};

void DrawKeys() {
    Page &p = g_page;
    const float s = p.s, size = kHelpSize * s, lh = 44.0f * s, half = (p.x1 - p.x0 - 2.0f * kCardPad * s) * 0.5f;
    for (const KeyGroup &g : kKeyGroups) {
        CardBegin(g.title);
        for (int i = 0; i < g.count; ++i) {
            const float x = p.x0 + kCardPad * s + half * float(i % 2), y = p.y + lh * float(i / 2);
            Text(p.dl, g_bold, size, ImVec2(x, y), kInk, g.lines[i].keys);
            Text(p.dl, g_font, size, ImVec2(x + half * 0.46f, y), kInkDim, g.lines[i].pad);
        }
        p.y += lh * float((g.count + 1) / 2) + 6.0f * s;
        CardEnd();
    }
    Note("The keyboard plays as the controller: player 1, or player 2 with F1 > Controls > Keyboard.");
}

// ---- F1 > Controls: a profile (Xbox, PS2, Custom) and its buttons, one box an action --------------
//
// A box takes the buttons pressed next (several held together: any of them does it).
bool g_listen_armed;        // the buttons that started it are up
int g_listen_bits;          // pressed since
uint64_t g_listen_t0;

// The buttons of bits, as the pad shows them, from x around the line cy.
void DrawBits(ImDrawList *dl, int bits, float x, float cy, float s) {
    static const char *const names[8] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT"};
    const float r = 18.0f * s, size = kSmallSize * s;
    if (!bits) {
        Text(dl, g_font, kRowSize * s, ImVec2(x, cy - Measure(g_font, kRowSize * s, "A").y * 0.5f), kInkDim, "none");
        return;
    }
    bool first = true;
    for (int i = 0; i < 8; ++i) {
        if (!((bits >> i) & 1)) continue;
        if (!first) {
            Centred(dl, g_font, size, ImVec2(x, cy), ImVec2(x + 20.0f * s, cy), kInkDim, "/");
            x += 20.0f * s;
        }
        first = false;
        const float w = i < 4 ? r * 2.0f : Measure(g_bold, size, names[i]).x + 24.0f * s;
        if (i < 4) {
            Face(dl, i, ImVec2(x + r, cy), r, s);
        } else {
            dl->AddRectFilled(ImVec2(x, cy - r), ImVec2(x + w, cy + r), Col(kSlate), r);
            Centred(dl, g_bold, size, ImVec2(x, cy), ImVec2(x + w, cy), kWhite, names[i]);
        }
        x += w;
    }
}

// The buttons held now, as SSX3_BTN_* bits: the first controller, and the keys that play as them
// (the Keyboard tab: Z A, X B, C X, V Y, E Black = LB, Q White = RB, 1 LT, 3 RT).
int HeldBits() {
    int bits = 0;
    if (g_pad) {
        static const SDL_GamepadButton b[6] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
                                               SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
                                               SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER};
        for (int i = 0; i < 6; ++i)
            if (SDL_GetGamepadButton(g_pad, b[i])) bits |= 1 << i;
        if (SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000) bits |= SSX3_BTN_LT;
        if (SDL_GetGamepadAxis(g_pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000) bits |= SSX3_BTN_RT;
    }
    static const ImGuiKey keys[8] = {ImGuiKey_Z, ImGuiKey_X, ImGuiKey_C, ImGuiKey_V,
                                     ImGuiKey_E, ImGuiKey_Q, ImGuiKey_1, ImGuiKey_3};
    for (int i = 0; i < 8; ++i)
        if (ImGui::IsKeyDown(keys[i])) bits |= 1 << i;
    return bits;
}

void Listen(int act) {
    g_listen = act;
    g_listen_armed = false;
    g_listen_bits = 0;
    g_listen_t0 = SDL_GetTicks();
}

// While a box waits: the buttons pressed until all are up again are its new ones. Back (Backspace,
// Delete) leaves it without, Start (Esc) or 6 seconds without a press keep the old.
void PollListen() {
    int *bind = &g_ssx3_settings.binds[g_ssx3_settings.controls_profile][g_listen];
    const bool back = (g_pad && SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_BACK)) ||
                      ImGui::IsKeyPressed(ImGuiKey_Backspace, false) || ImGui::IsKeyPressed(ImGuiKey_Delete, false);
    const bool cancel = (g_pad && SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_START)) ||
                        ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    const int held = HeldBits();
    if (back || cancel) {
        if (back && *bind) { *bind = 0; Changed(); }
        g_listen = -1;
        return;
    }
    if (!g_listen_armed) {
        g_listen_armed = held == 0;
        return;
    }
    g_listen_bits |= held;
    if (g_listen_bits && !held) {
        if (*bind != g_listen_bits) { *bind = g_listen_bits; Changed(); }
        g_listen = -1;
    } else if (!g_listen_bits && SDL_GetTicks() - g_listen_t0 > 6000) {
        g_listen = -1;
    }
}

void DrawControls(const Tab &tab) {
    Page &p = g_page;
    Ssx3Settings &st = S();
    int *binds = st.binds[st.controls_profile];
    const float s = p.s;
    ImVec2 a, b;

    CardBegin("PROFILE");
    Setting(tab.items[0]);
    const Hit reset = Row("Reset profile", "Puts this profile's buttons back as they came. Custom: empty again.",
                          ButtonWidth("Reset", -1, s), &a, &b);
    if (reset.press) {
        int def[SSX3_ACT_COUNT];
        ssx3_controls_preset(st.controls_profile, def);
        if (memcmp(def, binds, sizeof def)) { memcpy(binds, def, sizeof def); Changed(); }
    }
    Button(p.dl, a, b, "Reset", -1, false, reset.on, s);
    CardEnd();

    static const struct { const char *title, *note; int first, count; } cards[3] = {
        {"RIDING", "Press A or click, then the new button. Right click: none.", SSX3_ACT_JUMP, 4},
        {"GRABS", "Two grabs together make combos and ubers.", SSX3_ACT_METHOD, 4},
        {"PUNCH, RECOVER", "Recover gets you up after a fall; cleared, it is Boost's button.", SSX3_ACT_PUNCH_L, 3}};
    for (const auto &c : cards) {
        CardBegin(c.title);
        Note(c.note);
        for (int act = c.first; act < c.first + c.count; ++act) {
            const Hit hit = Row(ssx3_action_names[act], nullptr, 0.0f, &a, &b);
            if (hit.press) Listen(act);
            if (p.input && binds[act] && Hover(a, b) && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                binds[act] = 0;
                Changed();
            }
            Field(a, b, hit.on);
            const float x = a.x + 18.0f * s, cy = (a.y + b.y) * 0.5f;
            if (g_listen == act) {
                p.dl->AddRectFilled(a, b, Col(kBar), 12.0f * s);
                Text(p.dl, g_font, kRowSize * s, ImVec2(x, cy - Measure(g_font, kRowSize * s, "A").y * 0.5f),
                     kWhite, g_listen_bits ? "let go..." : "press...");
            } else {
                // Recover without buttons of its own is on boost's: shown so.
                DrawBits(p.dl, act == SSX3_ACT_RECOVER && !binds[act] ? binds[SSX3_ACT_BOOST] : binds[act], x, cy, s);
            }
        }
        CardEnd();
    }

    CardBegin("OPTIONS");
    for (int i = 1; i < tab.count; ++i) Setting(tab.items[i]);
    CardEnd();
}

void Ask(bool restart) {
    g_confirm = true;
    g_confirm_restart = restart;
    g_confirm_sel = 1;
}

// "Quit SSX 3?" (or "Restart SSX 3?") over the menu: two buttons, Cancel first in focus.
void DrawConfirm(ImVec2 wp, ImVec2 we, float s, bool input) {
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(wp, we, Col(ImVec4(0.02f, 0.06f, 0.12f, 0.6f)), 22.0f * s);
    const float w = 660.0f * s, h = 270.0f * s, x = (wp.x + we.x - w) * 0.5f, y = (wp.y + we.y - h) * 0.5f;
    Shaded(dl, ImVec2(x, y), ImVec2(x + w, y + h), kSkyTL, kSkyBR, 22.0f * s, 0, ImVec2(1, 1));
    Text(dl, g_bold, kTitleSize * s * 0.8f, ImVec2(x + 40.0f * s, y + 30.0f * s), kInk,
         g_confirm_restart ? "Restart SSX 3?" : "Quit SSX 3?");
    Text(dl, g_font, kHelpSize * s, ImVec2(x + 40.0f * s, y + 96.0f * s), kInkDim, "Progress since the last save is lost.");
    const char *names[2] = {g_confirm_restart ? "Restart game" : "Quit game", "Cancel"};
    int pick = input && g_page.accept ? g_confirm_sel : input && g_page.back ? 1 : -1;
    float bx = x + 40.0f * s;
    for (int i = 0; i < 2; ++i) {
        const ImVec2 a(bx, y + h - (kControlH + 38.0f) * s), b(bx + ButtonWidth(names[i], -1, s), a.y + kControlH * s);
        const bool hot = input && Hover(a, b);
        if (hot && MouseMoved()) g_confirm_sel = i;
        if (hot && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) pick = i;
        Button(dl, a, b, names[i], -1, i == 0, g_confirm_sel == i, s);
        bx = b.x + 24.0f * s;
    }
    if (input && (g_page.left || g_page.right || g_page.up || g_page.down)) g_confirm_sel ^= 1;
    if (pick < 0) return;
    g_confirm = false;
    if (pick == 0) {
        if (void (*fn)(void) = g_confirm_restart ? g_restart : g_quit) fn();
    }
}

// The left column: the logo tile and name, a line per page, the keys that drive the menu.
void DrawSidebar(ImDrawList *dl, const Tab *tabs, int ntabs, ImVec2 wp, ImVec2 we, float s) {
    const float cx = (wp.x + we.x) * 0.5f, t = 38.0f * s, ty = wp.y + 72.0f * s, x0 = wp.x + 28.0f * s, x1 = we.x - 22.0f * s;
    Shaded(dl, wp, we, kSideT, kSideB, 22.0f * s, ImDrawFlags_RoundCornersLeft, ImVec2(0, 1));
    Shaded(dl, ImVec2(cx - t, ty - t), ImVec2(cx + t, ty + t), kBand, kBar, 18.0f * s, 0, ImVec2(0, 1));
    Glyph(dl, 1, ImVec2(cx, ty), t * 0.6f, Col(kWhite), 3.2f * s);
    Centred(dl, g_bold, 42.0f * s, ImVec2(cx, ty + 70.0f * s), ImVec2(cx, ty + 70.0f * s), kWhite, "SSX 3");
    Centred(dl, g_font, 20.0f * s, ImVec2(cx, ty + 106.0f * s), ImVec2(cx, ty + 106.0f * s), kIce, "S E T T I N G S");

    float y = ty + 146.0f * s;
    for (int i = 0; i < ntabs; ++i) {
        const ImVec2 a(x0, y), b(x1, y + 60.0f * s);
        const bool hot = g_page.input && Hover(a, b);
        if (hot && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) g_tab = i;
        if (g_tab == i) dl->AddRectFilled(a, b, Col(kBar), 16.0f * s);
        else if (hot) dl->AddRectFilled(a, b, Col(kWhite, 0.14f), 16.0f * s);
        const float cy = (a.y + b.y) * 0.5f, size = kRowSize * s;
        Glyph(dl, i, ImVec2(a.x + 36.0f * s, cy), 14.0f * s, Col(kWhite), 2.4f * s);
        Text(dl, g_font, size, ImVec2(a.x + 68.0f * s, cy - Measure(g_font, size, "A").y * 0.5f), kWhite, tabs[i].name);
        y = b.y + 8.0f * s;
    }

    static const char *const hints[3][2] = {{"F1 / Esc", "close"}, {"Back + Start", "controller"}, {"LB / RB, Tab", "pages"}};
    const float size = kSmallSize * s, lh = 34.0f * s;
    const ImVec2 a(x0, we.y - 34.0f * s - 3.0f * lh - 24.0f * s), b(x1, we.y - 34.0f * s);
    dl->AddRectFilled(a, b, Col(kWhite, 0.08f), 14.0f * s);
    dl->AddRect(a, b, Col(kIce, 0.45f), 14.0f * s, 0, 1.5f * s);
    for (int i = 0; i < 3; ++i) {
        const ImVec2 at(a.x + 16.0f * s, a.y + 12.0f * s + lh * float(i));
        Text(dl, g_bold, size, at, kWhite, hints[i][0]);
        Text(dl, g_font, size, ImVec2(at.x + Measure(g_bold, size, hints[i][0]).x + 10.0f * s, at.y), kIce, hints[i][1]);
    }
}

void DrawMenu() {
    const ImGuiIO &io = ImGui::GetIO();
    const float s = UiScale();
    int ntabs;
    const Tab *tabs = Tabs(&ntabs);
    g_tab = std::clamp(g_tab, 0, ntabs - 1);

    // The keys and the controller. A dialog, an open list or a box that waits for a button has
    // them to itself, from the frame after it came up.
    Page &p = g_page;
    p.up = Pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp);
    p.down = Pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown);
    p.left = Pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft);
    p.right = Pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight);
    p.accept = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
               ImGui::IsKeyPressed(ImGuiKey_Space, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
    p.back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    const bool confirm = g_confirm, drop = g_drop != nullptr, listening = g_listen >= 0;
    if (listening) PollListen();
    p.input = !confirm && !drop && !listening;
    if (p.input && (p.accept || p.left || p.right)) p.reveal = true;   // the wheel may have moved it out of view
    static ImVec2 last;   // the window got another size (Display mode, a drag): the rows moved
    if (last.x != io.DisplaySize.x || last.y != io.DisplaySize.y) p.reveal = true;
    last = io.DisplaySize;
    p.s = s;
    p.count = 0;

    const ImVec2 size(std::min(1500.0f * s, io.DisplaySize.x * 0.96f), std::min(1080.0f * s, io.DisplaySize.y * 0.96f));
    const ImVec2 wp((io.DisplaySize.x - size.x) * 0.5f, (io.DisplaySize.y - size.y) * 0.5f), we(wp.x + size.x, wp.y + size.y);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_NoBackground;
    ImGui::SetNextWindowPos(wp, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 12.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 6.0f * s);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, kSlate);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, kBar);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, kBar);
    ImGui::Begin("##ssx3_settings", nullptr, flags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float side = wp.x + 330.0f * s, L = side + 40.0f * s, R = we.x - 40.0f * s;
    Shaded(dl, wp, we, kSkyTL, kSkyBR, 22.0f * s, 0, ImVec2(1, 1));
    DrawSidebar(dl, tabs, ntabs, wp, ImVec2(side, we.y), s);
    dl->AddRect(ImVec2(wp.x + s, wp.y + s), ImVec2(we.x - s, we.y - s), Col(kSideB, 0.6f), 21.0f * s, 0, 2.0f * s);
    Band(dl, wp, we, s);

    // The page: its title, then its cards, which scroll.
    const Tab &tab = tabs[g_tab];
    const float page_y = wp.y + 146.0f * s, foot_y = we.y - 104.0f * s;
    Text(dl, g_font, kSmallSize * s, ImVec2(L, wp.y + 28.0f * s), kInkDim, "SSX 3  SETTINGS");
    Text(dl, g_bold, kTitleSize * s, ImVec2(L, wp.y + 54.0f * s), kInk, tab.name);
    Dashed(dl, L, R, page_y - 12.0f * s, s);
    ImGui::SetCursorScreenPos(ImVec2(L - 10.0f * s, page_y));
    ImGui::BeginChild(tab.name, ImVec2(R - L + 20.0f * s, foot_y - page_y), 0,
                      flags | (p.input ? 0 : ImGuiWindowFlags_NoScrollWithMouse));
    p.dl = ImGui::GetWindowDrawList();
    p.x0 = L;
    p.x1 = R - 16.0f * s;
    p.y = ImGui::GetCursorScreenPos().y + 8.0f * s;
    if (!strcmp(tab.name, "Controls")) {
        DrawControls(tab);
    } else if (!tab.count) {
        DrawKeys();
    } else {
        for (int i = 0; i < tab.count; ++i) {
            if (tab.items[i].card) {
                if (i) CardEnd();
                CardBegin(tab.items[i].card);
            }
            Setting(tab.items[i]);
        }
        CardEnd();
    }
    ImGui::SetCursorScreenPos(ImVec2(L, p.y - 14.0f * s));
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
    ImGui::EndChild();
    const int rows = p.count;
    p.reveal = false;

    // The foot: a note, and the buttons.
    int &sel = g_sel[g_tab];
    auto button = [&](float right, float y, const char *label, int face, bool primary, bool *press) {
        const ImVec2 a(right - ButtonWidth(label, face, s), y), b(right, y + kControlH * s);
        const Hit hit = Control(a, b);
        Button(dl, a, b, label, face, primary, hit.on, s);
        *press = hit.press;
        return a.x;
    };
    bool quit = false, restart = false, close = false;
    Dashed(dl, L, R, foot_y + 8.0f * s, s);
    const float by = foot_y + 26.0f * s;
    float note_r = R - ButtonWidth("Quit game", 3, s);
    if (g_restart_needed) note_r = button(note_r - 20.0f * s, by, "Restart now", 2, true, &restart);
    button(R, by, "Quit game", 3, false, &quit);
    button(R, wp.y + 34.0f * s, "Close", 1, false, &close);
    char note[160];
    if (g_listen >= 0)
        snprintf(note, sizeof note, "Press the button for %s; hold two to use either. Back or Backspace: none. "
                 "Start or Esc: cancel.", ssx3_action_names[g_listen]);
    else
        snprintf(note, sizeof note, "%s", g_restart_needed ? "Some changes apply after a restart."
                                                           : "Changes are saved automatically.");
    const float note_w = note_r - L - 24.0f * s;
    Text(dl, g_font, kHelpSize * s, ImVec2(L, by + (kControlH * s - Measure(g_font, kHelpSize * s, note, note_w).y) * 0.5f),
         g_restart_needed || g_listen >= 0 ? kBurnt : kInkDim, note, note_w);

    if (g_confirm) DrawConfirm(wp, we, s, confirm);
    if (g_drop) DrawDrop(wp, we, s, drop);

    if (sel < 0) sel = rows ? 0 : p.count - 1;   // a page's first visit: its first row, or Close
    sel = std::min(sel, p.count - 1);
    if (p.input) {
        if (p.up || p.down) {
            sel = (sel + (p.up ? p.count - 1 : 1)) % p.count;
            p.reveal = true;
        }
        if (g_restart_needed && sel == rows + (p.left ? 1 : 0) && (p.left || p.right)) sel += p.left ? -1 : 1;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Tab, false)))
            g_tab = (g_tab + ntabs - 1) % ntabs;
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_Tab, false))
            g_tab = (g_tab + 1) % ntabs;
        if (quit || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) Ask(false);
        if (restart || (g_restart_needed && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) ||
                                             ImGui::IsKeyPressed(ImGuiKey_R, false))))
            Ask(true);
        close |= p.back;
    }

    ImGui::End();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(3);
    if (close) SetOpen(false);
}

// Back + Start on the first controller toggles the menu, on the press of the pair.
void PollChord() {
    if (!g_pad) {
        int n = 0;
        SDL_JoystickID *ids = SDL_GetGamepads(&n);
        if (ids && n > 0) g_pad = SDL_OpenGamepad(ids[0]);
        SDL_free(ids);
    } else if (!SDL_GamepadConnected(g_pad)) {
        SDL_CloseGamepad(g_pad);
        g_pad = nullptr;
    }
    bool back = g_pad && SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_BACK);
    bool start = g_pad && SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_START);
    bool b = g_pad && SDL_GetGamepadButton(g_pad, SDL_GAMEPAD_BUTTON_EAST);   // B also closes it
    bool held = back && start;
    if (held && !g_chord_held) SetOpen(!g_open);
    g_chord_held = held;
    // Closed with the pair or B: the game gets the pad back once they are up,
    // so it does not take them for its own Back, Start or B.
    if (!g_open) xbox_InputSetBlocked(back || start || b ? (g_release_wait ? 1 : 0) : 0);
    if (!back && !start && !b) g_release_wait = false;
}

// The windowed rectangle, saved a second after it last moved.
void SaveWindowRect() {
    int x, y, w, h;
    unsigned gen = nv2a_vk_window_rect(&x, &y, &w, &h);
    uint64_t now = SDL_GetTicks();
    if (gen != g_rect_gen && w > 0 && h > 0) {
        g_rect_gen = gen;
        g_ssx3_settings.win_x = x;
        g_ssx3_settings.win_y = y;
        g_ssx3_settings.win_w = w;
        g_ssx3_settings.win_h = h;
        g_rect_due = now + 1000;
    }
    if (g_rect_due && now >= g_rect_due) {
        g_rect_due = 0;
        ssx3_settings_save();
    }
}

void OverlayInit(const Nv2aVkOverlayInfo *info) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;

    // Nunito, compiled in; Segoe UI (which ships with Windows) if it would not load.
    auto mem = [&io](const unsigned char *data, unsigned int size) -> ImFont * {
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;   // static data
        return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(data), int(size), kRowSize, &cfg);
    };
    auto file = [&io](const char *name) -> ImFont * {
#ifdef _WIN32
        char path[MAX_PATH];
        snprintf(path, sizeof path, "C:\\Windows\\Fonts\\%s", name);
        return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? io.Fonts->AddFontFromFileTTF(path, kRowSize)
                                                                   : nullptr;
#else
        (void)io;
        (void)name;
        return nullptr;   // the compiled-in fonts only
#endif
    };
    g_font = mem(g_font_nunito_SemiBold, g_font_nunito_SemiBold_size);
    g_bold = mem(g_font_nunito_ExtraBold, g_font_nunito_ExtraBold_size);
    if (!g_font) g_font = file("seguisb.ttf");
    if (!g_bold) g_bold = file("segoeuib.ttf");
    if (!g_font) g_font = io.Fonts->AddFontDefault();
    if (!g_bold) g_bold = g_font;
    io.FontDefault = g_font;
    ImGui::GetStyle().FontSizeBase = kRowSize;

    ImGui_ImplSDL3_InitForVulkan(static_cast<SDL_Window *>(info->window));

    g_format = static_cast<VkFormat>(info->format);
    ImGui_ImplVulkan_InitInfo vi = {};
    vi.ApiVersion = info->api_version;
    vi.Instance = static_cast<VkInstance>(info->instance);
    vi.PhysicalDevice = static_cast<VkPhysicalDevice>(info->physical_device);
    vi.Device = static_cast<VkDevice>(info->device);
    vi.QueueFamily = info->queue_family;
    vi.Queue = static_cast<VkQueue>(info->queue);
    vi.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_IMAGE_SAMPLER_POOL_SIZE;
    vi.MinImageCount = 2;
    vi.ImageCount = std::max<uint32_t>(2, info->image_count);
    vi.UseDynamicRendering = true;
    vi.PipelineInfoMain.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    vi.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    vi.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &g_format;
    g_ready = ImGui_ImplVulkan_Init(&vi);
    if (!g_ready) fprintf(stderr, "[MENU] the settings menu could not start (ImGui Vulkan)\n");
    // SSX3_MENU_OPEN=1: open from the start (scripted checks have no keyboard).
    const char *open = getenv("SSX3_MENU_OPEN");
    if (g_ready && open && *open == '1') SetOpen(true);
    const char *tab = getenv("SSX3_MENU_TAB");   // and on this tab (0 = Display)
    if (tab) g_tab = atoi(tab);
}

int OverlayEvent(const void *ev) {
    const SDL_Event *e = static_cast<const SDL_Event *>(ev);
    if (!g_ready) return 0;
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_F1) {
        if (!e->key.repeat) SetOpen(!g_open);
        return 1;
    }
    static const bool snap = getenv("SSX3_SNAP") != nullptr;
    if (snap && e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_F9) {
        if (!e->key.repeat) g_ssx3_snap_req++;
        return 1;
    }
    // Controllers plugged in or out while the menu is closed: ImGui still
    // needs to know, for its controller navigation.
    if (e->type == SDL_EVENT_GAMEPAD_ADDED || e->type == SDL_EVENT_GAMEPAD_REMOVED) {
        ImGui_ImplSDL3_ProcessEvent(e);
        return 0;
    }
    if (!g_open) return 0;
    ImGui_ImplSDL3_ProcessEvent(e);
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
        return 1;   // the game sees none of the menu's keys
    default:
        return 0;
    }
}

void OverlayDraw(void *cmd, void *view, uint32_t width, uint32_t height) {
    // A movie frame in the last 8 flips: the next one shows 4:3 (pillarboxed at
    // 16:9); gameplay and menus are 16:9 frames (the renderer's mark). Movies run
    // at 25 fps and the game flips at 60, so not every flip brings a movie frame:
    // without the hold the picture switched between 4:3 and 16:9 several times a
    // second (glitches; at a high render scale with MSAA the renderer rebuilt its
    // targets at every switch).
    static long movie_seen;
    static int flips_since_movie = 1000;
    long movies = g_ssx3_movie_frames;
    flips_since_movie = movies != movie_seen ? 0 : flips_since_movie + (flips_since_movie < 1000);
    movie_seen = movies;
    // Wider than 16:9 (Fit the screen): race frames fill the screen, the rest (menus, loading screens)
    // shows at 16:9 as with that setting. A race frame: the race ran in the last 8 flips (not paused).
    static long race_seen;
    static int flips_since_race = 1000;
    long races = g_ssx3_race_frames;
    flips_since_race = races != race_seen ? 0 : flips_since_race + (flips_since_race < 1000);
    race_seen = races;
    bool race = flips_since_race <= 8, wider = xbox_video_aspect() > 16.0 / 9.0 + 0.01;
    xbox_SetPresentWide(flips_since_movie <= 8 ? 0 : wider && !race ? 2 : 1);
    ssx3_screen_view(race);
    // The race HUD (the game's two 2D programs, textured and flat, in 640x480 units) at 16:9 in the
    // middle instead of stretched across: every HUD draw pressed toward the centre alike, so panels keep
    // their text.
    static bool squash_mode;
    if (!squash_mode) {
        squash_mode = true;
        nv2a_vk_set_hud_squash_edges(0);
        nv2a_vk_set_hud_squash_also(0xBAED9488u);
    }
    nv2a_vk_set_hud_squash(race && wider ? 0x337A8238u : 0u, xbox_video_aspect() * 9.0 / 16.0);
    // Split screen, while its HUD items are moved (not under the pause menu): pressed past 0..640 too, and
    // each player's half-wide screen effect not pressed
    static long moves_seen;
    static int flips_since_move = 1000;
    long moves = g_ssx3_hud2d_moves;
    flips_since_move = moves != moves_seen ? 0 : flips_since_move + (flips_since_move < 1000);
    moves_seen = moves;
    nv2a_vk_set_hud_squash_halves(race && wider && g_ssx3_players >= 2 && flips_since_move <= 8);
    // A race frame without the race HUD (under 8 of its draws a flip for 8 flips; a race draws about 50):
    // the menus after the race, laid out past 0..640 (the selection bar -56..240), pressed whole
    static long draws_seen;
    static int flips_since_draw = 1000;
    long draws = g_ssx3_hud2d_draws;
    flips_since_draw = draws - draws_seen >= 8 ? 0 : flips_since_draw + (flips_since_draw < 1000);
    draws_seen = draws;
    nv2a_vk_set_hud_squash_all(race && wider && flips_since_draw > 8);
    if (!g_ready) return;
    SaveWindowRect();
    PollChord();
    if (!g_open) return;

    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    DrawMenu();
    ImGui::Render();
    ImDrawData *dd = ImGui::GetDrawData();
    if (!dd || dd->DisplaySize.x <= 0.0f || dd->DisplaySize.y <= 0.0f) return;

    VkCommandBuffer cb = static_cast<VkCommandBuffer>(cmd);
    VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ca.imageView = static_cast<VkImageView>(view);
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent.width = width;
    ri.renderArea.extent.height = height;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    vkCmdBeginRendering(cb, &ri);
    ImGui_ImplVulkan_RenderDrawData(dd, cb);
    vkCmdEndRendering(cb);
}

int OverlayActive() { return g_open ? 1 : 0; }

const Nv2aVkOverlay kOverlay = {OverlayInit, OverlayEvent, OverlayDraw, OverlayActive};

}  // namespace

extern "C" void ssx3_menu_install(void (*quit)(void), void (*restart)(void)) {
    g_quit = quit;
    g_restart = restart;
    g_vsync_start = g_ssx3_settings.vsync;
    g_widescreen_start = g_ssx3_settings.widescreen;
    g_interp_start = g_ssx3_settings.interpolation;
    g_hdtex_start = g_ssx3_settings.hd_textures;
    memcpy(g_binds_start, g_ssx3_settings.binds[g_ssx3_settings.controls_profile], sizeof g_binds_start);
    nv2a_vk_set_overlay(&kOverlay);
}
