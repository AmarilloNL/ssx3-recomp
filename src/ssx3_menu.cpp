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

// The look and the way it works follow the game's own menus: a sky panel under
// a deeper sky header with the white "• Settings", a rounded orange band down
// the left and along the bottom, one line per setting changed with left and
// right, the chosen line on the orange bar, and its explanation in the slate
// strip at the foot with the controller's button hints. Shapes, colours and the
// Nunito font only; nothing of the game's own art. Text contrast 6.9:1 or better.
const ImVec4 kSkyTL(0.63f, 0.80f, 0.92f, 1.0f), kSkyBR(0.90f, 0.95f, 0.99f, 1.0f);
const ImVec4 kHeadL(0.17f, 0.36f, 0.56f, 1.0f), kHeadR(0.33f, 0.56f, 0.76f, 1.0f);
const ImVec4 kBand(0.93f, 0.43f, 0.08f, 1.0f);       // the orange frame
const ImVec4 kBar(0.72f, 0.28f, 0.04f, 1.0f);        // the selection bar
const ImVec4 kInk(0.07f, 0.14f, 0.24f, 1.0f);
const ImVec4 kInkDim(0.13f, 0.22f, 0.32f, 1.0f);
const ImVec4 kDash(0.30f, 0.37f, 0.45f, 0.85f);
const ImVec4 kSlate(0.22f, 0.38f, 0.54f, 0.96f);
const ImVec4 kWhite(1.0f, 1.0f, 1.0f, 1.0f);
const ImVec4 kWarn(1.0f, 0.87f, 0.45f, 1.0f);
const ImVec4 kPadA(0.33f, 0.70f, 0.16f, 1.0f);
const ImVec4 kPadB(0.82f, 0.16f, 0.12f, 1.0f);
const ImVec4 kPadY(0.90f, 0.70f, 0.08f, 1.0f);
const ImVec4 kPadX(0.16f, 0.42f, 0.82f, 1.0f);

// Sizes for a 1440p screen, scaled to the window's height.
constexpr float kDesignHeight = 1440.0f;
constexpr float kTitleSize = 54.0f;
constexpr float kRowSize = 34.0f;
constexpr float kTabSize = 30.0f;
constexpr float kHelpSize = 28.0f;
constexpr float kSmallSize = 24.0f;
constexpr float kRowH = 66.0f;
constexpr int kListRows = 5;                         // the list area's height, in rows

ImFont *g_font;    // Nunito SemiBold
ImFont *g_bold;    // Nunito ExtraBold: the title
VkFormat g_format;
bool g_ready;
bool g_open;
int g_tab;
int g_sel[8];      // the chosen row of each tab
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
    return std::clamp(ImGui::GetIO().DisplaySize.y / kDesignHeight, 0.5f, 2.0f);
}

void SetOpen(bool open) {
    if (open == g_open) return;
    g_open = open;
    g_confirm = false;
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
bool ScaleFits(int k) { return nv2a_vk_render_scale_fits((double)k, 0) != 0; }
bool AaFits(int m) { return nv2a_vk_antialiasing_fits(m) != 0; }

// One line: a choice among values, or the volume (0-100 in fives).
struct Item {
    const char *label;
    const char *help;
    int *value;
    const Choice *choices;   // null: the volume
    int count;
    bool (*fits)(int);       // false: a value this PC can't use, skipped
};
template <size_t N>
Item Pick(const char *label, const char *help, int *value, const Choice (&c)[N], bool (*fits)(int) = nullptr) {
    return Item{label, help, value, c, int(N), fits};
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
         {Pick("Display mode", "Borderless fills the screen without changing its mode.", &S().display_mode,
               kDisplayModes),
          Pick("Aspect ratio",
               "16:9 draws the slopes wide, as on a widescreen TV (menus are stretched). Fit the screen "
               "widens the view to your screen's shape, 21:9 and 32:9 too. Movies stay 4:3. "
               "Applies after a restart.",
               &S().widescreen, kAspect),
          Pick("VSync", "Waits for the screen's refresh: no tearing. Applies after a restart.", &S().vsync, kOffOn),
          Pick("Frame interpolation",
               "A frame between each two the game makes, for 100 Hz+ screens. Restart to apply.",
               &S().interpolation, kOffOn),
          Pick("FPS counter", "Shown in the top-left corner.", &S().fps_counter, kFpsCounter),
          Pick("Skip logos", "Starts without the EA and THX logo movies. Takes effect the next time the game "
               "starts.", &S().skip_intro, kOffOn)},
         6},
        {"Graphics",
         {Pick("Resolution", "How many pixels the game is drawn with. Sizes too big for this GPU are skipped.",
               &S().render_scale, kScales, ScaleFits),
          Pick("Anti-aliasing", "Smooths jagged edges.", &S().antialiasing, kAntiAliasing, AaFits),
          Pick("Texture filtering", "Sharper snow and tracks at an angle. Costs next to nothing.", &S().anisotropy,
               kAniso),
          Pick("HD textures",
               "Draws texture packs put in the textures folder, next to your saves (userdata\\textures). "
               "PCSX2 packs of the PS2 release work too. Applies after a restart.",
               &S().hd_textures, kOffOn),
          Pick("Dump textures",
               "For making packs: every texture the game shows is saved once as a PNG in textures-dump, next "
               "to your saves, named the way a pack needs it.",
               &S().dump_textures, kOffOn)},
         5},
        {"Audio", {Item{"Volume", "All of the game's sound and music.", &S().volume, nullptr, 0, nullptr}}, 1},
        {"Controls", {}, 0},   // its own page: DrawControls
        {"Cheats",
         {Pick("Unlimited boost",
               "The boost never runs out: the game's own My Rules option, on in every event.",
               &S().cheat_boost, kOffOn),
          Pick("No knockdowns", "Nobody can be knocked down: not you, not the other riders.",
               &S().cheat_no_knockdowns, kOffOn),
          Pick("Head start", "You set off before the other riders, as the game's biggest head start.",
               &S().cheat_head_start, kOffOn),
          Pick("Fast recovery", "You get back up quicker after a fall.", &S().cheat_fast_recovery, kOffOn),
          Pick("Super AI", "Not a help: the other riders race at the game's hardest level.", &S().cheat_super_ai,
               kOffOn),
          Pick("Max uber", "UBER filled from the start: the next level of ubertricks is always open.",
               &S().cheat_uber, kOffOn),
          Pick("Max super uber", "SUPER filled and kept full: the extra boost never runs out.",
               &S().cheat_super_uber, kOffOn),
          Pick("Always trick boost",
               "As if you just took a Trick Boost pickup, in every event: Super Pipe and Slopestyle too. Off: "
               "gone at once.",
               &S().cheat_trick_boost, kOffOn),
          Pick("Max stats",
               "Every rider's seven stats at the top, as if bought in the Lodge. Saved with your profile: "
               "they stay after turning this off.",
               &S().cheat_stats, kOffOn),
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
        {"Keyboard", {}, 0},
    };
    *n = int(std::size(tabs));
    return tabs;
}

int IndexOf(const Item &it) {
    for (int i = 0; i < it.count; ++i)
        if (it.choices[i].value == *it.value) return i;
    return -1;
}

// The next usable value that way (dir -1 or +1); wrap: past the end to the start.
int Step(const Item &it, int dir, bool wrap) {
    int i = IndexOf(it);
    if (i < 0) i = 0;
    for (int k = 1; k < it.count; ++k) {
        int j = i + dir * k;
        if (wrap) j = (j % it.count + it.count) % it.count;
        else if (j < 0 || j >= it.count) return -1;
        if (!it.fits || it.fits(it.choices[j].value)) return j;
    }
    return -1;
}

void Change(const Item &it, int dir, bool wrap) {
    if (!it.choices) {
        int v = std::clamp(*it.value + dir * 5, 0, 100);
        if (wrap && *it.value == 100 && dir > 0) v = 0;
        if (v != *it.value) { *it.value = v; Changed(); }
        return;
    }
    int j = Step(it, dir, wrap);
    if (j >= 0 && it.choices[j].value != *it.value) {
        *it.value = it.choices[j].value;
        Changed();
    }
}

// ---- drawing ---------------------------------------------------------------

ImVec2 Measure(ImFont *f, float size, const char *t, float wrap = 0.0f) {
    return f->CalcTextSizeA(size, FLT_MAX, wrap, t);
}
void Text(ImDrawList *dl, ImFont *f, float size, ImVec2 at, const ImVec4 &c, const char *t, float wrap = 0.0f) {
    dl->AddText(f, size, at, Col(c), t, nullptr, wrap);
}

// A dashed line, horizontal or vertical.
void Dashed(ImDrawList *dl, ImVec2 a, ImVec2 b, float s) {
    const float dash = 10.0f * s, gap = 6.0f * s, th = 2.0f * s;
    const bool horiz = b.x - a.x > b.y - a.y;
    const float len = horiz ? b.x - a.x : b.y - a.y;
    for (float t = 0.0f; t < len; t += dash + gap) {
        const float e = std::min(t + dash, len);
        if (horiz)
            dl->AddRectFilled(ImVec2(a.x + t, a.y), ImVec2(a.x + e, a.y + th), Col(kDash));
        else
            dl->AddRectFilled(ImVec2(a.x, a.y + t), ImVec2(a.x + th, a.y + e), Col(kDash));
    }
}

// The frame: a hollow orange band down the left side, round the bottom-left
// corner and along the bottom.
void Band(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float s) {
    const float th = 9.0f * s, r = 52.0f * s, gap = 22.0f * s;
    for (int k = 0; k < 2; ++k) {
        const float in = 12.0f * s + k * gap;              // two parallel strokes: a hollow band
        const float rr = r - k * gap;
        const ImVec2 c(p0.x + in + rr, p1.y - in - rr);
        dl->PathLineTo(ImVec2(p0.x + in, p0.y + 90.0f * s + k * gap));
        dl->PathArcTo(c, rr, 3.14159265f, 3.14159265f * 0.5f);
        dl->PathLineTo(ImVec2(p1.x - 120.0f * s - k * gap, p1.y - in));
        dl->PathStroke(Col(kBand), ImDrawFlags_None, th);
    }
}

// A triangle pointing left (dir -1) or right (+1), centred on c.
void Arrow(ImDrawList *dl, ImVec2 c, float h, int dir, ImU32 col) {
    const float w = h * 0.8f * float(dir);
    dl->AddTriangleFilled(ImVec2(c.x - w * 0.5f, c.y - h * 0.5f), ImVec2(c.x + w * 0.5f, c.y),
                          ImVec2(c.x - w * 0.5f, c.y + h * 0.5f), col);
}

// A controller button hint: the coloured round button, its letter, its action.
// Returns its width; draw = false only measures.
float PadHint(ImDrawList *dl, ImVec2 at, const ImVec4 &col, const char *letter, const char *label, float size,
              float s, bool draw = true) {
    const float r = size * 0.52f;
    const float w = r * 2.0f + 8.0f * s + Measure(g_font, size, label).x;
    if (!draw) return w;
    const ImVec2 c(at.x + r, at.y + size * 0.55f);
    dl->AddCircleFilled(c, r, Col(col));
    dl->AddCircle(c, r, Col(kWhite, 0.85f), 0, 1.5f * s);
    const ImVec2 lt = Measure(g_bold, size * 0.72f, letter);
    Text(dl, g_bold, size * 0.72f, ImVec2(c.x - lt.x * 0.5f, c.y - lt.y * 0.5f), kWhite, letter);
    Text(dl, g_font, size, ImVec2(at.x + r * 2.0f + 8.0f * s, at.y), kWhite, label);
    return w;
}

// A shoulder-button tag (LB / RB) beside the tabs.
float Shoulder(ImDrawList *dl, ImVec2 at, float h, const char *t, float s) {
    const ImVec2 ts = Measure(g_bold, kSmallSize * s, t);
    const float w = ts.x + 20.0f * s;
    dl->AddRectFilled(at, ImVec2(at.x + w, at.y + h), Col(kSlate), h * 0.5f);
    Text(dl, g_bold, kSmallSize * s, ImVec2(at.x + 10.0f * s, at.y + (h - ts.y) * 0.5f), kWhite, t);
    return w;
}

bool Hover(ImVec2 a, ImVec2 b) { return ImGui::IsMouseHoveringRect(a, b, false); }
bool Clicked(ImVec2 a, ImVec2 b) { return Hover(a, b) && ImGui::IsMouseClicked(ImGuiMouseButton_Left); }
bool MouseMoved() {
    const ImVec2 d = ImGui::GetIO().MouseDelta;
    return d.x != 0.0f || d.y != 0.0f;
}
bool Pressed(ImGuiKey a, ImGuiKey b = ImGuiKey_None, ImGuiKey c = ImGuiKey_None) {
    return ImGui::IsKeyPressed(a, true) || (b != ImGuiKey_None && ImGui::IsKeyPressed(b, true)) ||
           (c != ImGuiKey_None && ImGui::IsKeyPressed(c, true));
}

// One setting's line: label right-aligned at the middle, "< value >" to its right.
void DrawItem(ImDrawList *dl, const Item &it, float x0, float x1, float y, bool on, float s, bool *hit_left,
              bool *hit_right) {
    const float h = kRowH * s, size = kRowSize * s, mid = x0 + (x1 - x0) * 0.47f;
    const ImVec4 &ink = on ? kWhite : kInk;
    if (on) dl->AddRectFilled(ImVec2(x0, y + 3.0f * s), ImVec2(x1, y + h - 3.0f * s), Col(kBar), h * 0.5f);
    const ImVec2 ls = Measure(g_font, size, it.label);
    Text(dl, g_font, size, ImVec2(mid - ls.x, y + (h - ls.y) * 0.5f), ink, it.label);

    // the value between its arrows
    const float va = mid + 46.0f * s, vb = x1 - 34.0f * s, cy = y + h * 0.5f, ah = 20.0f * s;
    const bool can_l = it.choices ? Step(it, -1, false) >= 0 : *it.value > 0;
    const bool can_r = it.choices ? Step(it, +1, false) >= 0 : *it.value < 100;
    const ImU32 arrow = on ? Col(kWhite) : Col(kBar);
    Arrow(dl, ImVec2(va, cy), ah, -1, can_l ? arrow : (on ? Col(kWhite, 0.3f) : Col(kBar, 0.25f)));
    Arrow(dl, ImVec2(vb, cy), ah, +1, can_r ? arrow : (on ? Col(kWhite, 0.3f) : Col(kBar, 0.25f)));
    *hit_left = Clicked(ImVec2(va - 30.0f * s, y), ImVec2(va + 30.0f * s, y + h));
    *hit_right = Clicked(ImVec2(va + 30.0f * s, y), ImVec2(vb + 30.0f * s, y + h));
    if (it.choices) {
        const int i = IndexOf(it);
        const char *v = i >= 0 ? it.choices[i].label : "";
        const ImVec2 vs = Measure(g_font, size, v);
        Text(dl, g_font, size, ImVec2((va + vb - vs.x) * 0.5f, y + (h - vs.y) * 0.5f), ink, v);
    } else {
        // the volume as the game shows a rider's stats: a row of cells, then the number
        char num[8];
        snprintf(num, sizeof num, "%d%%", *it.value);
        const float nw = Measure(g_font, size, "100%").x, cells_a = va + 26.0f * s, cells_b = vb - 30.0f * s - nw;
        const int n = 10, lit = (*it.value + 5) / 10;
        const float cw = (cells_b - cells_a) / n, ch = h * 0.42f;
        for (int k = 0; k < n; ++k) {
            const ImVec2 a(cells_a + k * cw + 2.0f * s, cy - ch * 0.5f), b(cells_a + (k + 1) * cw - 2.0f * s, cy + ch * 0.5f);
            if (k < lit)
                dl->AddRectFilled(a, b, on ? Col(kWhite) : Col(kBar), 3.0f * s);
            else
                dl->AddRect(a, b, on ? Col(kWhite, 0.7f) : Col(kInkDim, 0.6f), 3.0f * s, 0, 2.0f * s);
        }
        const ImVec2 ns = Measure(g_font, size, num);
        Text(dl, g_font, size, ImVec2(vb - 22.0f * s - ns.x, y + (h - ns.y) * 0.5f), ink, num);
    }
}

// The keyboard tab: the toolkit's key map (input/keyboard.c) in three groups, a heading over each,
// the keys in one column and the controller part they stand for in the next.
struct KeyLine {
    const char *keys, *pad;
};
struct KeyGroup {
    const char *title;
    KeyLine lines[6];
    int count;
};
const KeyGroup kKeyGroups[] = {
    {"Sticks",
     {{"W  A  S  D", "Left stick"},
      {"Keypad 8 4 2 6", "Left stick"},
      {"I  J  K  L", "Right stick"},
      {"Shift", "Left stick click"},
      {"Ctrl", "Right stick click"}},
     5},
    {"Buttons",
     {{"Z", "A"}, {"X", "B"}, {"C", "X"}, {"V", "Y"}, {"Enter", "Start"}, {"Backspace", "Back"}},
     6},
    {"Shoulders and d-pad",
     {{"Q", "White"}, {"E", "Black"}, {"1", "Left trigger"}, {"3", "Right trigger"}, {"Arrow keys", "D-pad"}},
     5},
};

void DrawKeys(ImDrawList *dl, float x0, float x1, float y, float s) {
    const float size = kSmallSize * s, lh = size * 1.6f;
    const float at[3] = {0.0f, 0.40f, 0.65f};   // the sticks' lines are the longest
    for (int g = 0; g < 3; ++g) {
        const KeyGroup &kg = kKeyGroups[g];
        const float x = x0 + (x1 - x0) * at[g];
        float kw = 0.0f;   // the group's widest key: the controller names line up after it
        for (int i = 0; i < kg.count; ++i) kw = std::max(kw, Measure(g_bold, size, kg.lines[i].keys).x);
        Text(dl, g_bold, size, ImVec2(x, y), kBar, kg.title);
        for (int i = 0; i < kg.count; ++i) {
            const float yy = y + lh * float(i + 1) + 6.0f * s;
            Text(dl, g_bold, size, ImVec2(x, yy), kInk, kg.lines[i].keys);
            Text(dl, g_font, size, ImVec2(x + kw + 22.0f * s, yy), kInkDim, kg.lines[i].pad);
        }
    }
}

// ---- F1 > Controls: a profile (Xbox, PS2, Custom) and its buttons, one box an action --------------
//
// The page's controls in order: the three profiles, Reset, Vibration, Keyboard, then the actions (SSX3_ACT_*)
// in three cards. A box takes the buttons pressed next (several held together: any of them does it).
constexpr int kCtlProfiles = 0, kCtlReset = 3, kCtlVibration = 4, kCtlKeyboard = 5, kCtlActions = 6,
              kCtlCount = kCtlActions + SSX3_ACT_COUNT;
int g_cfocus = kCtlActions;
int g_listen = -1;          // the action whose box waits for buttons, or -1
bool g_listen_armed;        // the buttons that started it are up
int g_listen_bits;          // pressed since
uint64_t g_listen_t0;

const char *kCtlHelp[] = {
    "Xbox: the game's own buttons. PS2: the grabs on the shoulders (L1 LB, L2 LT, R1 RB, R2 RT). Custom: "
    "empty, yours to fill. All three can be changed.",
    "Puts this profile's buttons back as they came. Custom: empty again.",
    "The controller rumbles when the game asks for it.",
    "Player 1: the keyboard and controller 1 both play player 1. Player 2: the keyboard is player 2 (two "
    "players with one controller); player 1 then needs a controller.",
};

// The buttons of bits, as the pad shows them: coloured round face buttons, slate shoulder tags.
// Returns the width; draw = false only measures.
float DrawBits(ImDrawList *dl, int bits, ImVec2 at, float h, float s, bool on, bool draw = true) {
    static const char *const names[8] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT"};
    static const ImVec4 *const face[4] = {&kPadA, &kPadB, &kPadX, &kPadY};
    float x = at.x;
    bool first = true;
    if (!bits) {
        const ImVec2 ts = Measure(g_font, h * 0.8f, "none");
        if (draw) Text(dl, g_font, h * 0.8f, ImVec2(x, at.y + (h - ts.y) * 0.5f), on ? kWhite : kInkDim, "none");
        return ts.x;
    }
    for (int i = 0; i < 8; ++i) {
        if (!((bits >> i) & 1)) continue;
        if (!first) {
            const ImVec2 ts = Measure(g_font, h * 0.7f, "/");
            if (draw) Text(dl, g_font, h * 0.7f, ImVec2(x + 6.0f * s, at.y + (h - ts.y) * 0.5f), on ? kWhite : kInkDim, "/");
            x += ts.x + 12.0f * s;
        }
        first = false;
        const ImVec2 ts = Measure(g_bold, h * 0.6f, names[i]);
        if (i < 4) {
            const float r = h * 0.5f;
            if (draw) {
                const ImVec2 c(x + r, at.y + r);
                dl->AddCircleFilled(c, r, Col(*face[i]));
                dl->AddCircle(c, r, Col(kWhite, 0.85f), 0, 1.5f * s);
                Text(dl, g_bold, h * 0.6f, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), kWhite, names[i]);
            }
            x += r * 2.0f;
        } else {
            const float w = ts.x + 18.0f * s;
            if (draw) {
                dl->AddRectFilled(ImVec2(x, at.y), ImVec2(x + w, at.y + h), Col(on ? kInk : kSlate), h * 0.5f);
                Text(dl, g_bold, h * 0.6f, ImVec2(x + 9.0f * s, at.y + (h - ts.y) * 0.5f), kWhite, names[i]);
            }
            x += w;
        }
    }
    return x - at.x;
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

// The nearest control that way (dx or dy -1 / +1) from the focused one.
int NavMove(const ImVec2 *c, int cur, int dx, int dy) {
    int best = cur;
    float best_d = FLT_MAX;
    for (int i = 0; i < kCtlCount; ++i) {
        const float ax = c[i].x - c[cur].x, ay = c[i].y - c[cur].y;
        const float along = dx ? ax * float(dx) : ay * float(dy), across = std::fabs(dx ? ay : ax);
        if (i == cur || along <= 1.0f) continue;
        const float d = along + across * 3.0f;
        if (d < best_d) { best_d = d; best = i; }
    }
    return best;
}

// The page in the list's place; returns the focused control's explanation.
const char *DrawControls(ImDrawList *dl, float x0, float x1, float y0, float h, float s, bool input) {
    Ssx3Settings &st = S();
    int *binds = st.binds[st.controls_profile];
    const float size = kSmallSize * s, ph = 46.0f * s;
    ImVec2 lo[kCtlCount], hi[kCtlCount], mid[kCtlCount];
    int clicked = -1, rclicked = -1;
    auto box = [&](int i, ImVec2 a, ImVec2 b) {
        lo[i] = a;
        hi[i] = b;
        mid[i] = ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        if (!input) return;
        if (Hover(a, b)) {
            if (MouseMoved()) g_cfocus = i;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = i;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) rclicked = i;
        }
    };
    auto pill = [&](int i, float x, const char *t, bool chosen) {
        const ImVec2 ts = Measure(g_font, size, t);
        const ImVec2 a(x, y0), b(x + ts.x + 40.0f * s, y0 + ph);
        box(i, a, b);
        dl->AddRectFilled(a, b, chosen ? Col(kBar) : Col(kWhite, 0.55f), ph * 0.5f);
        if (g_cfocus == i) dl->AddRect(a, b, Col(chosen ? kInk : kBar), ph * 0.5f, 0, 3.0f * s);
        Text(dl, g_font, size, ImVec2(a.x + 20.0f * s, a.y + (ph - ts.y) * 0.5f), chosen ? kWhite : kInk, t);
        return b.x;
    };

    // The top line: Profile [Xbox] [PS2] [Custom] .......... [Reset] [Vibration: On]
    {
        const ImVec2 ls = Measure(g_bold, size, "Profile");
        Text(dl, g_bold, size, ImVec2(x0 + 14.0f * s, y0 + (ph - ls.y) * 0.5f), kBar, "Profile");
        float x = x0 + 14.0f * s + ls.x + 18.0f * s;
        for (int p = 0; p < SSX3_PROFILE_COUNT; ++p)
            x = pill(kCtlProfiles + p, x, ssx3_profile_names[p], st.controls_profile == p) + 10.0f * s;
        const char *vib = st.vibration ? "Vibration: on" : "Vibration: off";
        const char *kb = st.keyboard_player ? "Keyboard: player 2" : "Keyboard: player 1";
        const float vw = Measure(g_font, size, vib).x + 40.0f * s, rw = Measure(g_font, size, "Reset").x + 40.0f * s;
        const float kw = Measure(g_font, size, kb).x + 40.0f * s;
        pill(kCtlVibration, x1 - vw, vib, false);
        pill(kCtlKeyboard, x1 - vw - 10.0f * s - kw, kb, false);
        pill(kCtlReset, x1 - vw - kw - 20.0f * s - rw, "Reset", false);
    }

    // Three cards: Riding, Grabs, Punch.
    struct Card { const char *title; int first, count; float w; };
    const Card cards[3] = {{"Riding", SSX3_ACT_JUMP, 4, 0.37f},
                           {"Grabs", SSX3_ACT_METHOD, 4, 0.37f},
                           {"Punch, recover", SSX3_ACT_PUNCH_L, 3, 0.26f}};
    const float gap = 16.0f * s, cy0 = y0 + ph + 18.0f * s, cy1 = y0 + h, cw_all = x1 - x0 - 2.0f * gap;
    const float rh = (cy1 - cy0 - 44.0f * s) / 4.0f, bh = std::min(rh - 12.0f * s, 40.0f * s);
    float cx = x0;
    for (const Card &c : cards) {
        const float cw = cw_all * c.w;
        dl->AddRectFilled(ImVec2(cx, cy0), ImVec2(cx + cw, cy1), Col(kWhite, 0.45f), 18.0f * s);
        Text(dl, g_bold, size, ImVec2(cx + 18.0f * s, cy0 + 8.0f * s), kBar, c.title);
        for (int k = 0; k < c.count; ++k) {
            const int act = c.first + k, i = kCtlActions + act;
            const float ry = cy0 + 40.0f * s + k * rh;
            const char *label = ssx3_action_names[act];
            if (act == SSX3_ACT_PUNCH_L || act == SSX3_ACT_PUNCH_R) label = k ? "Right" : "Left";
            const ImVec2 ls = Measure(g_font, size, label);
            Text(dl, g_font, size, ImVec2(cx + 18.0f * s, ry + (rh - ls.y) * 0.5f), kInk, label);
            const float bx0 = cx + cw * (c.first == SSX3_ACT_PUNCH_L ? 0.40f : 0.46f), bx1 = cx + cw - 14.0f * s;
            const ImVec2 a(bx0, ry + (rh - bh) * 0.5f), b(bx1, ry + (rh + bh) * 0.5f);
            box(i, a, b);
            const bool waiting = g_listen == act, on = g_cfocus == i;
            dl->AddRectFilled(a, b, waiting ? Col(kBar) : on ? Col(kBar, 0.85f) : Col(kWhite, 0.8f), bh * 0.5f);
            if (waiting) {
                const float pulse = 0.55f + 0.45f * std::sin(float(SDL_GetTicks() % 100000) * 0.008f);
                const char *t = g_listen_bits ? "let go..." : "press...";
                const ImVec2 ts = Measure(g_font, size, t);
                Text(dl, g_font, size, ImVec2((a.x + b.x - ts.x) * 0.5f, a.y + (bh - ts.y) * 0.5f), ImVec4(1, 1, 1, pulse), t);
            } else {
                // Recover without buttons of its own is on boost's: shown so.
                const int bits = act == SSX3_ACT_RECOVER && !binds[act] ? binds[SSX3_ACT_BOOST] : binds[act];
                const float gh = bh - 10.0f * s, w = DrawBits(dl, bits, ImVec2(0, 0), gh, s, on, false);
                DrawBits(dl, bits, ImVec2((a.x + b.x - w) * 0.5f, a.y + 5.0f * s), gh, s, on);
            }
        }
        cx += cw + gap;
    }

    // Mouse and keys.
    if (input) {
        auto activate = [&](int i) {
            if (i < kCtlReset) {
                if (st.controls_profile != i) { st.controls_profile = i; Changed(); }
            } else if (i == kCtlReset) {
                int def[SSX3_ACT_COUNT];
                ssx3_controls_preset(st.controls_profile, def);
                if (memcmp(def, binds, sizeof def)) { memcpy(binds, def, sizeof def); Changed(); }
            } else if (i == kCtlVibration) {
                st.vibration = !st.vibration;
                Changed();
            } else if (i == kCtlKeyboard) {
                st.keyboard_player = !st.keyboard_player;
                Changed();
            } else {
                Listen(i - kCtlActions);
            }
        };
        if (clicked >= 0) { g_cfocus = clicked; activate(clicked); }
        if (rclicked >= kCtlActions && binds[rclicked - kCtlActions]) {   // right click: no button
            binds[rclicked - kCtlActions] = 0;
            Changed();
        }
        const bool up = Pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp);
        const bool down = Pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown);
        const bool left = Pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft);
        const bool right = Pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight);
        if (up || down || left || right)
            g_cfocus = NavMove(mid, g_cfocus, left ? -1 : right ? 1 : 0, up ? -1 : down ? 1 : 0);
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
            ImGui::IsKeyPressed(ImGuiKey_Space, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false))
            activate(g_cfocus);
    }

    static char help[400];
    if (g_listen >= 0) {
        snprintf(help, sizeof help,
                 "Press the button for %s; hold two to use either. Back or Backspace: none. Start or Esc: cancel.",
                 ssx3_action_names[g_listen]);
    } else if (g_cfocus >= kCtlActions) {
        const int act = g_cfocus - kCtlActions;
        snprintf(help, sizeof help, "%s: press A or click, then the new button. Right click clears it.%s",
                 ssx3_action_names[act],
                 act >= SSX3_ACT_METHOD && act <= SSX3_ACT_INDY ? " Two grabs together make combos and ubers."
                 : act == SSX3_ACT_RECOVER ? " Recover gets you up after a fall; cleared, it is Boost's button."
                                           : "");
    } else {
        snprintf(help, sizeof help, "%s", kCtlHelp[g_cfocus < kCtlReset ? 0 : g_cfocus - kCtlReset + 1]);
    }
    return help;
}

void Ask(bool restart) {
    g_confirm = true;
    g_confirm_restart = restart;
    g_confirm_sel = 1;
}
void Confirmed() {
    void (*fn)(void) = g_confirm_restart ? g_restart : g_quit;
    if (fn) fn();
}

// "Quit SSX 3?" (or "Restart SSX 3?") over the panel: two lines, the chosen one on the bar.
void DrawConfirm(ImDrawList *dl, ImVec2 wp, ImVec2 we, float s) {
    dl->AddRectFilled(wp, we, Col(ImVec4(0.02f, 0.06f, 0.12f, 0.55f)), 22.0f * s);
    const float w = 640.0f * s, h = 330.0f * s, x = (wp.x + we.x - w) * 0.5f, y = (wp.y + we.y - h) * 0.5f;
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), Col(kWhite), 22.0f * s);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, ImVec2(x, y), ImVec2(x + w, y + h),
                                                  Col(kSkyTL), Col(kSkyBR));
    Text(dl, g_bold, kTitleSize * s * 0.8f, ImVec2(x + 40.0f * s, y + 26.0f * s), kInk,
         g_confirm_restart ? "Restart SSX 3?" : "Quit SSX 3?");
    Text(dl, g_font, kHelpSize * s, ImVec2(x + 40.0f * s, y + 94.0f * s), kInkDim,
         "Progress since the last save is lost.");
    const char *rows[2] = {g_confirm_restart ? "Restart game" : "Quit game", "Cancel"};
    for (int i = 0; i < 2; ++i) {
        const float ry = y + 150.0f * s + i * kRowH * s, rh = kRowH * s;
        const ImVec2 a(x + 30.0f * s, ry), b(x + w - 30.0f * s, ry + rh);
        if (Hover(a, b) && MouseMoved()) g_confirm_sel = i;
        if (g_confirm_sel == i) dl->AddRectFilled(ImVec2(a.x, a.y + 3.0f * s), ImVec2(b.x, b.y - 3.0f * s), Col(kBar), rh * 0.5f);
        const ImVec2 ts = Measure(g_font, kRowSize * s, rows[i]);
        Text(dl, g_font, kRowSize * s, ImVec2((a.x + b.x - ts.x) * 0.5f, ry + (rh - ts.y) * 0.5f),
             g_confirm_sel == i ? kWhite : kInk, rows[i]);
        if (Clicked(a, b)) {
            if (i == 0) Confirmed();
            g_confirm = false;
        }
    }
}

void DrawMenu() {
    const ImGuiIO &io = ImGui::GetIO();
    const float s = UiScale();
    int ntabs;
    const Tab *tabs = Tabs(&ntabs);
    g_tab = std::clamp(g_tab, 0, ntabs - 1);

    // Geometry, top to bottom (design pixels x s).
    const float W = std::min(1200.0f * s, io.DisplaySize.x * 0.96f);
    const float head = 100.0f * s, tabs_y = head + 24.0f * s, tabs_h = 50.0f * s;
    const float list_y = tabs_y + tabs_h + 22.0f * s, list_h = kListRows * kRowH * s;
    const float strip_y = list_y + list_h + 16.0f * s, strip_h = 150.0f * s;
    const float H = strip_y + strip_h + 44.0f * s;

    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - W) * 0.5f, (io.DisplaySize.y - H) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(W, H), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::Begin("##ssx3_settings", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoNav);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos(), we(wp.x + W, wp.y + H);
    const float L = wp.x + 76.0f * s, R = we.x - 56.0f * s;

    // Panel, header, band.
    {
        int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(wp, we, Col(kWhite), 22.0f * s);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, wp, we, Col(kSkyTL), Col(kSkyBR));
        v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(wp, ImVec2(we.x, wp.y + head), Col(kWhite), 22.0f * s, ImDrawFlags_RoundCornersTop);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, wp, ImVec2(we.x, wp.y),
                                                      Col(kHeadL), Col(kHeadR));
    }
    Band(dl, wp, we, s);

    // Title, its line to the edge, the dashed rule.
    {
        const char *title = "\xE2\x80\xA2 Settings";
        const float ts = kTitleSize * s;
        const ImVec2 sz = Measure(g_bold, ts, title), at(L, wp.y + (head - sz.y) * 0.5f);
        Text(dl, g_bold, ts, ImVec2(at.x + 2.0f * s, at.y + 2.0f * s), ImVec4(0, 0, 0, 0.30f), title);
        Text(dl, g_bold, ts, at, kWhite, title);
        const float ly = at.y + sz.y * 0.60f;
        dl->AddRectFilled(ImVec2(at.x + sz.x + 24.0f * s, ly), ImVec2(we.x, ly + 2.0f * s), Col(kWhite, 0.9f));
        Dashed(dl, ImVec2(L - 14.0f * s, wp.y + head), ImVec2(we.x - 24.0f * s, 0.0f), s);
    }

    // Tabs: LB, the names (the open one on the bar), RB; a restart tag at the right.
    {
        const float y = wp.y + tabs_y, size = kTabSize * s;
        float x = L;
        x += Shoulder(dl, ImVec2(x, y + 8.0f * s), tabs_h - 16.0f * s, "LB", s) + 12.0f * s;
        for (int i = 0; i < ntabs; ++i) {
            const ImVec2 ts = Measure(g_font, size, tabs[i].name);
            const ImVec2 a(x, y), b(x + ts.x + 36.0f * s, y + tabs_h);
            const bool on = g_tab == i;
            if (on)
                dl->AddRectFilled(a, b, Col(kBar), tabs_h * 0.5f);
            else if (!g_confirm && Hover(a, b))
                dl->AddRectFilled(a, b, Col(kWhite, 0.5f), tabs_h * 0.5f);
            Text(dl, g_font, size, ImVec2(x + 18.0f * s, y + (tabs_h - ts.y) * 0.5f), on ? kWhite : kInk,
                 tabs[i].name);
            if (!g_confirm && Clicked(a, b)) g_tab = i;
            x = b.x + 6.0f * s;
        }
        Shoulder(dl, ImVec2(x + 6.0f * s, y + 8.0f * s), tabs_h - 16.0f * s, "RB", s);
        if (g_restart_needed) {   // a button: restarts the game (asked first)
            const char *t = "Restart to apply";
            const ImVec2 ts = Measure(g_font, kSmallSize * s, t);
            const ImVec2 a(R - ts.x - 28.0f * s, y + 8.0f * s), b(R, y + tabs_h - 8.0f * s);
            const bool hot = !g_confirm && g_listen < 0 && Hover(a, b);
            dl->AddRectFilled(a, b, Col(hot ? kBar : kWarn), (b.y - a.y) * 0.5f);
            Text(dl, g_font, kSmallSize * s, ImVec2(a.x + 14.0f * s, a.y + (b.y - a.y - ts.y) * 0.5f),
                 hot ? kWhite : kInk, t);
            if (hot && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) Ask(true);
        }
    }

    // The list.
    const Tab &tab = tabs[g_tab];
    int &sel = g_sel[g_tab];
    sel = tab.count ? std::clamp(sel, 0, tab.count - 1) : 0;
    const float x0 = L - 14.0f * s, x1 = R;
    const bool controls = !strcmp(tab.name, "Controls");
    if (g_listen >= 0 && !controls) g_listen = -1;
    if (g_listen >= 0) PollListen();
    const bool listening = g_listen >= 0;
    const char *controls_help = controls ? DrawControls(dl, x0, x1, wp.y + list_y, list_h, s, !g_confirm && !listening) : nullptr;
    if (tab.count == 0 && !controls)
        DrawKeys(dl, L, R, wp.y + list_y + 8.0f * s, s);
    // More rows than fit: the list scrolls with the chosen one; small arrows say there is more.
    static int first[8];
    int &top = first[g_tab];
    // The mouse wheel scrolls the list a row a notch (a touchpad's fractions add up); the chosen line
    // stays among the rows shown.
    static float wheel;
    if (!g_confirm && tab.count > kListRows && io.MouseWheel != 0.0f) {
        wheel += io.MouseWheel;
        const int rows = int(wheel);
        wheel -= float(rows);
        top = std::clamp(top - rows, 0, tab.count - kListRows);
        sel = std::clamp(sel, top, top + kListRows - 1);
    }
    top = std::clamp(top, std::max(0, sel - kListRows + 1), sel);
    if (top > 0 || top + kListRows < tab.count) {
        const float ax = x1 + 22.0f * s, ay0 = wp.y + list_y, ay1 = ay0 + kListRows * kRowH * s, a = 9.0f * s;
        if (top > 0)
            dl->AddTriangleFilled(ImVec2(ax - a, ay0 + a * 1.6f), ImVec2(ax + a, ay0 + a * 1.6f), ImVec2(ax, ay0),
                                  Col(kInk));
        if (top + kListRows < tab.count)
            dl->AddTriangleFilled(ImVec2(ax - a, ay1 - a * 1.6f), ImVec2(ax + a, ay1 - a * 1.6f), ImVec2(ax, ay1),
                                  Col(kInk));
    }
    for (int i = top; i < tab.count && i < top + kListRows; ++i) {
        const float y = wp.y + list_y + (i - top) * kRowH * s;
        if (!g_confirm && MouseMoved() && Hover(ImVec2(x0, y), ImVec2(x1, y + kRowH * s))) sel = i;
        bool hl, hr;
        DrawItem(dl, tab.items[i], x0, x1, y, i == sel, s, &hl, &hr);
        if (!g_confirm && (hl || hr)) {
            sel = i;
            Change(tab.items[i], hl ? -1 : +1, false);
        }
    }

    // The foot: the chosen line's explanation, the button hints.
    {
        const float y = wp.y + strip_y, hs = kHelpSize * s;
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(we.x, y + strip_h), Col(kSlate), 28.0f * s,
                          ImDrawFlags_RoundCornersLeft);
        float hx = we.x - 34.0f * s;
        const float hy = y + strip_h - hs - 22.0f * s;
        struct { const ImVec4 *c; const char *l, *t; } hints[] = {
            {&kPadY, "Y", "Quit game"}, {&kPadX, "X", "Restart"}, {&kPadB, "B", "Close"}, {&kPadA, "A", "Change"}};
        for (auto &h : hints) {
            if (h.l[0] == 'X' && !g_restart_needed) continue;
            const float w = PadHint(dl, ImVec2(0, 0), *h.c, h.l, h.t, hs, s, false);
            hx -= w;
            PadHint(dl, ImVec2(hx, hy), *h.c, h.l, h.t, hs, s);
            if (!g_confirm && !listening && (h.l[0] == 'Y' || h.l[0] == 'X') &&
                Clicked(ImVec2(hx, hy), ImVec2(hx + w, hy + hs * 1.2f)))
                Ask(h.l[0] == 'X');
            hx -= 30.0f * s;
        }
        const char *help = controls ? controls_help : tab.count ? tab.items[sel].help
                                     : "The keyboard plays as the controller. F1 or Esc opens and closes this menu.";
        // Above the hints, never into them: a longer explanation gets smaller type to fit.
        const float tw = (we.x - 60.0f * s) - L, room = hy - (y + 14.0f * s) - 8.0f * s;
        float ts = hs;
        while (ts > hs * 0.7f && Measure(g_font, ts, help, tw).y > room) ts *= 0.95f;
        Text(dl, g_font, ts, ImVec2(L, y + 14.0f * s), kWhite, help, tw);
    }

    if (g_confirm) DrawConfirm(dl, wp, we, s);

    // Keys and the controller.
    const bool up = Pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp);
    const bool down = Pressed(ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown);
    const bool left = Pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft);
    const bool right = Pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight);
    const bool accept = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
                        ImGui::IsKeyPressed(ImGuiKey_Space, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
    const bool back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    bool close = false;
    if (listening || g_listen >= 0) {
        // a box waits for buttons: the menu's own keys are its until then
    } else if (g_confirm) {
        if (up || down) g_confirm_sel ^= 1;
        if (accept && g_confirm_sel == 0) Confirmed();
        if (accept || back) g_confirm = false;
    } else {
        if (controls) { /* DrawControls moved and chose */ }
        else if (tab.count && up) sel = (sel + tab.count - 1) % tab.count;
        if (tab.count && down) sel = (sel + 1) % tab.count;
        if (tab.count && (left || right)) Change(tab.items[sel], left ? -1 : +1, false);
        if (tab.count && accept) Change(tab.items[sel], +1, true);
        const bool shift = io.KeyShift;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || (shift && ImGui::IsKeyPressed(ImGuiKey_Tab, false)))
            g_tab = (g_tab + ntabs - 1) % ntabs;
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_Tab, false))
            g_tab = (g_tab + 1) % ntabs;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) Ask(false);
        if (g_restart_needed && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) ||
                                 ImGui::IsKeyPressed(ImGuiKey_R, false)))
            Ask(true);
        close = back;
    }

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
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
