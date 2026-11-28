// ssx3_menu.cpp - in-game settings menu (F1 / Back + Start), drawn with Dear ImGui
// over the renderer's picture through its overlay hook (nv2a_vk_set_overlay).
//
// Every control changes a setting in ssx3_settings and saves ssx3.toml at once, so
// the next launch starts the same way. Most apply at the next frame; the ones the
// renderer reads when its window opens say so in the footer.

#include <algorithm>
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>

#include <windows.h>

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

// The keyboard map (toolkit input/keyboard.h), for the Controls tab.
typedef struct xbox_key_row {
    const char *keys;
    uint8_t vk[2];
    uint8_t kind;
    uint16_t target;
    int8_t sign;
    const char *guest;
} xbox_key_row;
extern const xbox_key_row xbox_key_map[];
extern const size_t xbox_key_map_count;
}

namespace {

struct Choice {
    const char *label;
    int value;
};

const Choice kDisplayModes[] = {{"Windowed", NV2A_VK_DISPLAY_WINDOWED},
                                {"Borderless fullscreen", NV2A_VK_DISPLAY_BORDERLESS},
                                {"Fullscreen (exclusive)", NV2A_VK_DISPLAY_FULLSCREEN}};
const Choice kAspect[] = {{"4:3  (original)", 0}, {"16:9  widescreen", 1}};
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
const char *const kTabs[] = {"Display", "Graphics", "Audio", "Controls"};

// The look follows the game's own menus: a light sky-blue panel framed by a
// rounded orange band on the left and bottom, a white "• Title" with a thin
// line running off to the right, dashed steel dividers, dark ink text, the
// chosen item on a burnt-orange bar in white, and a slate strip at the foot
// with the controller's coloured button hints. Shapes and colours only.
// The panel: light sky top left to snow glow bottom right, under a deeper sky
// header for the white title. Text contrast 6.9:1 or better throughout.
const ImVec4 kSkyTL(0.63f, 0.80f, 0.92f, 1.0f), kSkyBR(0.90f, 0.95f, 0.99f, 1.0f);
const ImVec4 kHeadL(0.17f, 0.36f, 0.56f, 1.0f), kHeadR(0.33f, 0.56f, 0.76f, 1.0f);
const ImVec4 kBand(0.93f, 0.43f, 0.08f, 1.0f);       // the orange frame
const ImVec4 kBar(0.72f, 0.28f, 0.04f, 1.0f);        // the selection bar
const ImVec4 kBarHot(0.82f, 0.35f, 0.07f, 1.0f);
const ImVec4 kInk(0.07f, 0.14f, 0.24f, 1.0f);
const ImVec4 kInkDim(0.13f, 0.22f, 0.32f, 1.0f);
const ImVec4 kDash(0.30f, 0.37f, 0.45f, 0.85f);
const ImVec4 kSlate(0.22f, 0.38f, 0.54f, 0.94f);
const ImVec4 kWhite(1.0f, 1.0f, 1.0f, 1.0f);
const ImVec4 kWarn(1.0f, 0.87f, 0.45f, 1.0f);
const ImVec4 kPadA(0.33f, 0.70f, 0.16f, 1.0f);
const ImVec4 kPadB(0.82f, 0.16f, 0.12f, 1.0f);

// Fonts are made for a 1440p screen and scaled to the window's height.
constexpr float kDesignHeight = 1440.0f;
constexpr float kBodySize = 30.0f;
constexpr float kHelpSize = 24.0f;
constexpr float kTitleSize = 52.0f;
constexpr float kTabSize = 30.0f;

ImFont *g_body;    // regular: the settings
ImFont *g_help;    // regular, smaller: their explanations
ImFont *g_title;   // semibold: the title
VkFormat g_format;
bool g_ready;
bool g_open;
int g_tab;
bool g_restart_needed;
void (*g_quit)(void);
SDL_Gamepad *g_pad;
bool g_chord_held;
bool g_release_wait;   // the menu just closed: keep the pad until its buttons are up
unsigned g_rect_gen;
uint64_t g_rect_due;
// The row under the pointer or the controller, last frame and this one: its
// text goes white on the orange bar, which has to be known before it is drawn.
int g_row, g_hot_row, g_hot_next;
// Each row's top (and the table's bottom) as last drawn: the orange bar is a
// rounded shape drawn behind the table, where the table's own row colour
// could only be a square.
float g_row_top[16];

float UiScale() {
    return std::clamp(ImGui::GetIO().DisplaySize.y / kDesignHeight, 0.5f, 2.0f);
}

void SetOpen(bool open) {
    if (open == g_open) return;
    g_open = open;
    g_release_wait = !open;   // see PollChord
    // ImGui sees events only while the menu is open: a key let go while it was
    // closed would still be down to it.
    if (open && g_ready) ImGui::GetIO().ClearInputKeys();
    // While the menu is open the game must not see the keys and pad that drive it.
    xbox_InputSetBlocked(open ? 1 : 0);
    xbox_InputKeysClear();
}

// The settings read only when the game starts, as it started with them.
int g_vsync_start = -1, g_widescreen_start = -1;

void Changed() {
    ssx3_settings_apply(0);
    ssx3_settings_save();
    g_restart_needed = g_ssx3_settings.vsync != g_vsync_start ||
                       g_ssx3_settings.widescreen != g_widescreen_start;
}

ImU32 Col(const ImVec4 &c, float alpha = 1.0f) {
    return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

void PushStyle(float s) {
    const ImVec4 field(0.96f, 0.98f, 1.0f, 0.94f), field_hot(1.0f, 1.0f, 1.0f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));   // the gradient is drawn
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, kInk);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, kInkDim);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, field);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, field_hot);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, kWhite);
    ImGui::PushStyleColor(ImGuiCol_Button, kBar);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kBarHot);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kBand);
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.98f, 0.76f, 0.56f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.99f, 0.66f, 0.40f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.96f, 0.56f, 0.28f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, kBar);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, kBar);
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, kBand);
    ImGui::PushStyleColor(ImGuiCol_Separator, kDash);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.92f, 0.96f, 0.99f, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, ImVec4(1.0f, 1.0f, 1.0f, 0.18f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(kInkDim.x, kInkDim.y, kInkDim.z, 0.5f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, kBarHot);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, kBar);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, kBar);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.02f, 0.06f, 0.12f, 0.45f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 14.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 16.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 14.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(64.0f * s, 30.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f * s, 7.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(14.0f * s, 10.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(12.0f * s, 7.0f * s));
}

constexpr int kStyleColors = 25;
constexpr int kStyleVars = 10;

void PopStyle() {
    ImGui::PopStyleVar(kStyleVars);
    ImGui::PopStyleColor(kStyleColors);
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

// A controller button hint: the coloured round button, its letter, its action.
float PadHint(ImDrawList *dl, ImVec2 at, const ImVec4 &col, const char *letter, const char *label, float s) {
    const float h = ImGui::GetFontSize(), r = h * 0.48f;
    const ImVec2 c(at.x + r, at.y + h * 0.5f);
    dl->AddCircleFilled(c, r, Col(col));
    dl->AddCircle(c, r, Col(kWhite, 0.85f), 0, 1.5f * s);
    const ImVec2 lt = ImGui::CalcTextSize(letter);
    dl->AddText(ImVec2(c.x - lt.x * 0.5f, c.y - lt.y * 0.5f), Col(kWhite), letter);
    dl->AddText(ImVec2(at.x + r * 2.0f + 8.0f * s, at.y), Col(kWhite), label);
    return r * 2.0f + 8.0f * s + ImGui::CalcTextSize(label).x;
}

// The row being pointed at or moved to gets the orange bar and white text.
void RowFocus() {
    if (ImGui::IsItemHovered() || ImGui::IsItemFocused() || ImGui::IsItemActive()) g_hot_next = g_row;
}

// A settings row: name and a short explanation on the left, the control on the right.
void Row(const char *label, const char *help) {
    ImGui::TableNextRow();
    const bool hot = ++g_row == g_hot_row;
    ImGui::TableNextColumn();
    if (g_row < 15) g_row_top[g_row] = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().CellPadding.y;
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, hot ? kWhite : kInk);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    if (help) {
        ImGui::PushStyleColor(ImGuiCol_Text, hot ? ImVec4(1.0f, 0.93f, 0.86f, 1.0f) : kInkDim);
        ImGui::PushFont(g_help, kHelpSize);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(help);
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        ImGui::PopStyleColor();
    }
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

bool BeginRows(const char *id) {
    if (g_hot_row > 0 && g_hot_row < 15) {
        const float s = UiScale(), x0 = ImGui::GetWindowPos().x, x1 = x0 + ImGui::GetWindowWidth();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x0, g_row_top[g_hot_row] + 1.0f * s),
                                                  ImVec2(x1, g_row_top[g_hot_row + 1] - 1.0f * s), Col(kBar),
                                                  20.0f * s);
    }
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) return false;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.54f);
    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch, 0.46f);
    return true;
}

void EndRows() {
    ImGui::EndTable();
    if (g_row < 15) g_row_top[g_row + 1] = ImGui::GetItemRectMax().y;
}

// A drop-down over choices; fits(value) = false greys a choice out.
template <size_t N>
bool Combo(const char *id, int *value, const Choice (&choices)[N], bool (*fits)(int) = nullptr) {
    const char *preview = "";
    for (const Choice &c : choices)
        if (c.value == *value) preview = c.label;
    bool changed = false;
    // Its own arrow: a white triangle on an orange box (ImGui's takes the text colour).
    ImGui::PushStyleColor(ImGuiCol_Text, kInk);
    const bool open = ImGui::BeginCombo(id, preview, ImGuiComboFlags_NoArrowButton);
    RowFocus();
    {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        const float h = b.y - a.y, cx = b.x - h * 0.5f, cy = (a.y + b.y) * 0.5f, t = h * 0.18f;
        dl->AddRectFilled(ImVec2(b.x - h, a.y), b, Col(kBar), ImGui::GetStyle().FrameRounding,
                          ImDrawFlags_RoundCornersRight);
        dl->AddTriangleFilled(ImVec2(cx - t * 1.3f, cy - t * 0.7f), ImVec2(cx + t * 1.3f, cy - t * 0.7f),
                              ImVec2(cx, cy + t * 0.9f), Col(kWhite));
    }
    if (open) {
        for (const Choice &c : choices) {
            bool ok = !fits || fits(c.value);
            ImGui::BeginDisabled(!ok);
            if (ImGui::Selectable(c.label, c.value == *value) && c.value != *value) {
                *value = c.value;
                changed = true;
            }
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
    ImGui::PopStyleColor();
    return changed;
}

bool ScaleFits(int k) { return nv2a_vk_render_scale_fits((double)k, 0) != 0; }
bool AaFits(int m) { return nv2a_vk_antialiasing_fits(m) != 0; }

void DrawDisplayTab() {
    Ssx3Settings &s = g_ssx3_settings;
    if (!BeginRows("##display")) return;
    Row("Display mode", "Borderless fills the screen without changing its mode.");
    if (Combo("##display_mode", &s.display_mode, kDisplayModes)) Changed();
    Row("Aspect ratio", "16:9: the game draws the slopes wide, as on a widescreen TV (menus are stretched). Movies stay 4:3.");
    if (Combo("##aspect", &s.widescreen, kAspect)) Changed();
    Row("VSync", "Waits for the screen's refresh: no tearing.");
    bool vsync = s.vsync != 0;
    bool vsync_changed = ImGui::Checkbox("##vsync", &vsync);
    RowFocus();
    if (vsync_changed) {
        s.vsync = vsync ? 1 : 0;
        Changed();
    }
    Row("FPS counter", "Shown in the top-left corner.");
    if (Combo("##fps", &s.fps_counter, kFpsCounter)) Changed();
    EndRows();
}

void DrawGraphicsTab() {
    Ssx3Settings &s = g_ssx3_settings;
    if (!BeginRows("##graphics")) return;
    Row("Render resolution", "How many pixels the game is drawn with. Greyed out: too big for this GPU.");
    if (Combo("##scale", &s.render_scale, kScales, ScaleFits)) Changed();
    Row("Anti-aliasing", "Smooths jagged edges.");
    if (Combo("##aa", &s.antialiasing, kAntiAliasing, AaFits)) Changed();
    Row("Texture filtering", "Anisotropic filtering: sharper snow and tracks at an angle.");
    if (Combo("##aniso", &s.anisotropy, kAniso)) Changed();
    EndRows();
}

void DrawAudioTab() {
    Ssx3Settings &s = g_ssx3_settings;
    if (!BeginRows("##audio")) return;
    Row("Volume", "All of the game's sound and music.");
    int v = s.volume;
    bool moved = ImGui::SliderInt("##volume", &v, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    RowFocus();
    if (moved && v != s.volume) {
        s.volume = v;
        Changed();
    }
    EndRows();
}

void DrawControlsTab() {
    Ssx3Settings &s = g_ssx3_settings;
    if (BeginRows("##controls")) {
        Row("Vibration", "The controller rumbles when the game asks for it.");
        bool on = s.vibration != 0;
        bool flipped = ImGui::Checkbox("##vibration", &on);
        RowFocus();
        if (flipped) {
            s.vibration = on ? 1 : 0;
            Changed();
        }
        EndRows();
    }
    ImGui::PushFont(g_help, kHelpSize);
    ImGui::TextDisabled("Controllers work as they are. Back + Start (or F1) opens this menu.");
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::TextUnformatted("\xE2\x80\xA2 Keyboard");
    if (!ImGui::BeginTable("##keys", 4, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_RowBg))
        return;
    // Two key / control pairs per line.
    ImGui::PushFont(g_help, kHelpSize);
    for (size_t i = 0; i < xbox_key_map_count; ++i) {
        if (i % 2 == 0) ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(xbox_key_map[i].keys);
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", xbox_key_map[i].guest);
    }
    ImGui::PopFont();
    ImGui::EndTable();
}

// A button in the game's selection colours: orange, white text.
bool BarButton(const char *label) {
    ImGui::PushStyleColor(ImGuiCol_Text, kWhite);
    bool hit = ImGui::Button(label);
    ImGui::PopStyleColor();
    return hit;
}

void DrawQuitConfirm() {
    const ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(36.0f * UiScale(), 26.0f * UiScale()));
    if (ImGui::BeginPopupModal("##quit_confirm", nullptr,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Quit SSX 3?");
        ImGui::PushFont(g_help, kHelpSize);
        ImGui::TextDisabled("Progress since the last save is lost.");
        ImGui::PopFont();
        ImGui::Spacing();
        if (BarButton("Quit game") && g_quit) g_quit();
        ImGui::SameLine();
        if (BarButton("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void DrawMenu() {
    const ImGuiIO &io = ImGui::GetIO();
    const float s = UiScale();
    ImGui::GetStyle().FontScaleMain = s;
    PushStyle(s);
    static int tab_before = -1;
    g_row = 0;
    g_hot_row = g_tab == tab_before ? g_hot_next : 0;
    g_hot_next = 0;
    tab_before = g_tab;

    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(1200.0f * s, io.DisplaySize.x * 0.96f), 0.0f), ImGuiCond_Always);
    ImGui::Begin("##ssx3_settings", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoSavedSettings);
    const ImGuiStyle &style = ImGui::GetStyle();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
    const ImVec2 we(wp.x + ws.x, wp.y + ws.y);
    const float left = wp.x + style.WindowPadding.x, right = we.x - style.WindowPadding.x;

    // The panel: sky gradient, then the orange band.
    {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(wp, we, Col(kWhite), 22.0f * s);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, wp, we, Col(kSkyTL), Col(kSkyBR));
    }

    // Title: "• Settings" in white on the deeper header, a thin white line
    // from it to the edge, a dashed rule under both.
    ImGui::PushFont(g_title, kTitleSize);
    const char *title = "\xE2\x80\xA2 Settings";
    const ImVec2 tp = ImGui::GetCursorScreenPos();
    {
        // down to the dashed rule: the title, its spacing, the 2 px gap below
        const float hb = tp.y + ImGui::GetTextLineHeight() + style.ItemSpacing.y * 2.0f + 2.0f * s;
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(wp, ImVec2(we.x, hb), Col(kWhite), 22.0f * s, ImDrawFlags_RoundCornersTop);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, wp, ImVec2(we.x, wp.y),
                                                      Col(kHeadL), Col(kHeadR));
    }
    Band(dl, wp, we, s);
    dl->AddText(ImVec2(tp.x + 2.0f * s, tp.y + 2.0f * s), Col(kInk, 0.35f), title);
    ImGui::PushStyleColor(ImGuiCol_Text, kWhite);
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    const float th = ImGui::GetItemRectSize().y;
    dl->AddRectFilled(ImVec2(ImGui::GetItemRectMax().x + 22.0f * s, tp.y + th * 0.62f),
                      ImVec2(we.x, tp.y + th * 0.62f + 2.0f * s), Col(kWhite, 0.9f));
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
    Dashed(dl, ImVec2(left - 14.0f * s, ImGui::GetCursorScreenPos().y), ImVec2(right, 0.0f), s);
    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));

    // Tabs: plain words, the open one on the orange bar. LB / RB switch them.
    const int tabs = int(std::size(kTabs));
    ImGui::PushFont(g_body, kTabSize);
    for (int i = 0; i < tabs; ++i) {
        char id[16];
        snprintf(id, sizeof id, "##tab%d", i);
        const ImVec2 text = ImGui::CalcTextSize(kTabs[i]);
        const ImVec2 size(text.x + 36.0f * s, text.y + 10.0f * s);
        if (i) ImGui::SameLine(0.0f, 6.0f * s);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton(id, size)) g_tab = i;
        const bool on = g_tab == i, hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        if (on)
            dl->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), Col(kBar), size.y * 0.5f);
        else if (hot)
            dl->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), Col(kWhite, 0.45f), size.y * 0.5f);
        dl->AddText(ImVec2(at.x + 18.0f * s, at.y + 5.0f * s), on ? Col(kWhite) : Col(kInk), kTabs[i]);
    }
    ImGui::PopFont();
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) g_tab = (g_tab + tabs - 1) % tabs;
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) g_tab = (g_tab + 1) % tabs;
    ImGui::Dummy(ImVec2(0.0f, 4.0f * s));

    // Every tab the same height, so the window keeps its size between tabs.
    float row = ImGui::GetFrameHeight() + ImGui::GetTextLineHeight() * 0.82f + style.CellPadding.y * 2.0f +
                style.ItemSpacing.y;
    ImGui::BeginChild("##tab", ImVec2(0.0f, row * 6.0f + ImGui::GetTextLineHeightWithSpacing()),
                      ImGuiChildFlags_NavFlattened);
    switch (g_tab) {
    case 0: DrawDisplayTab(); break;
    case 1: DrawGraphicsTab(); break;
    case 2: DrawAudioTab(); break;
    default: DrawControlsTab(); break;
    }
    ImGui::EndChild();

    // Foot: a slate strip to the right edge -- the note, the button hints, Quit game.
    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
    const float sy = ImGui::GetCursorScreenPos().y, sh = ImGui::GetFrameHeight() + 20.0f * s;
    dl->AddRectFilled(ImVec2(left - 18.0f * s, sy), ImVec2(we.x, sy + sh), Col(kSlate), 24.0f * s,
                      ImDrawFlags_RoundCornersLeft);
    ImGui::SetCursorScreenPos(ImVec2(left, sy + 10.0f * s));
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, g_restart_needed ? kWarn : kWhite);
    ImGui::TextUnformatted(g_restart_needed ? "Some changes apply after a restart." : "Changes are saved automatically.");
    ImGui::PopStyleColor();
    const float quit_w = ImGui::CalcTextSize("Quit game").x + style.FramePadding.x * 2.0f;
    ImGui::SameLine(right - left + style.WindowPadding.x - quit_w);
    const float hy = ImGui::GetCursorScreenPos().y + style.FramePadding.y;
    if (BarButton("Quit game")) ImGui::OpenPopup("##quit_confirm");
    {
        float x = ImGui::GetItemRectMin().x - 28.0f * s;
        const float wb = ImGui::GetFontSize() * 0.96f + 8.0f * s + ImGui::CalcTextSize("Close").x;
        const float wa = ImGui::GetFontSize() * 0.96f + 8.0f * s + ImGui::CalcTextSize("Select").x;
        PadHint(dl, ImVec2(x - wb, hy), kPadB, "B", "Close", s);
        PadHint(dl, ImVec2(x - wb - 24.0f * s - wa, hy), kPadA, "A", "Select", s);
    }
    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
    DrawQuitConfirm();

    // Esc or the B button closes it, unless a list or the quit question is open.
    // (Last frame's too: ImGui shuts a list on that same press before this runs.)
    static bool popup_before;
    const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
    const bool close = !popup && !popup_before && !ImGui::IsAnyItemActive() &&
                       (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                        ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false));
    popup_before = popup;
    ImGui::End();
    PopStyle();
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

    // Segoe UI ships with Windows; ImGui's own font without it.
    auto load = [&io](const char *file, float size) -> ImFont * {
        char path[MAX_PATH];
        snprintf(path, sizeof path, "C:\\Windows\\Fonts\\%s", file);
        return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? io.Fonts->AddFontFromFileTTF(path, size)
                                                                   : nullptr;
    };
    g_body = load("segoeui.ttf", kBodySize);
    g_help = load("segoeui.ttf", kHelpSize);
    g_title = load("seguisb.ttf", kTitleSize);
    if (!g_body) g_body = io.Fonts->AddFontDefault();
    if (!g_help) g_help = g_body;
    if (!g_title) g_title = g_body;
    io.FontDefault = g_body;
    ImGui::GetStyle().FontSizeBase = kBodySize;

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
}

int OverlayEvent(const void *ev) {
    const SDL_Event *e = static_cast<const SDL_Event *>(ev);
    if (!g_ready) return 0;
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_F1) {
        if (!e->key.repeat) SetOpen(!g_open);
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
    // A movie frame since the last flip: the next one shows 4:3 (pillarboxed at
    // 16:9); gameplay and menus are 16:9 frames (the renderer's mark).
    static long movie_seen;
    long movies = g_ssx3_movie_frames;
    xbox_SetPresentWide(movies == movie_seen ? 1 : 0);
    movie_seen = movies;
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

const Nv2aVkOverlay kOverlay = {OverlayInit, OverlayEvent, OverlayDraw};

}  // namespace

extern "C" void ssx3_menu_install(void (*quit)(void)) {
    g_quit = quit;
    g_vsync_start = g_ssx3_settings.vsync;
    g_widescreen_start = g_ssx3_settings.widescreen;
    nv2a_vk_set_overlay(&kOverlay);
}
