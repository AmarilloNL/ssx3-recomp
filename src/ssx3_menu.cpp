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

// The look: a snowy-mountain resort's -- bright orange banners and selection
// bars over deep navy panels, sky blue lines, white bold italic headings.
const ImVec4 kOrange(0.97f, 0.49f, 0.13f, 1.0f);
const ImVec4 kOrangeHot(1.0f, 0.62f, 0.25f, 1.0f);
const ImVec4 kOrangeDeep(0.78f, 0.33f, 0.06f, 1.0f);
const ImVec4 kSky(0.55f, 0.80f, 0.96f, 1.0f);
const ImVec4 kIce(0.88f, 0.95f, 1.0f, 1.0f);
const ImVec4 kNavy(0.03f, 0.09f, 0.18f, 0.95f);
const ImVec4 kNavy2(0.06f, 0.16f, 0.29f, 1.0f);
const ImVec4 kNavy3(0.10f, 0.23f, 0.40f, 1.0f);
const ImVec4 kText(1.0f, 1.0f, 1.0f, 1.0f);
const ImVec4 kTextDim(0.86f, 0.93f, 1.0f, 0.92f);
const ImVec4 kWarn(1.0f, 0.80f, 0.35f, 1.0f);

// Fonts are made for a 1440p screen and scaled to the window's height.
constexpr float kDesignHeight = 1440.0f;
constexpr float kBodySize = 30.0f;
constexpr float kHelpSize = 24.0f;
constexpr float kTitleSize = 50.0f;
constexpr float kTabSize = 30.0f;

ImFont *g_body;    // bold: the settings
ImFont *g_help;    // regular: their explanations
ImFont *g_title;   // black italic: banner and tabs
VkFormat g_format;
bool g_ready;
bool g_open;
int g_tab;
bool g_restart_needed;
void (*g_quit)(void);
SDL_Gamepad *g_pad;
bool g_chord_held;
bool g_release_wait;   // the menu just closed: keep the pad until Back and Start are up
unsigned g_rect_gen;
uint64_t g_rect_due;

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
    ImGui::PushStyleColor(ImGuiCol_WindowBg, kNavy);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kSky.x, kSky.y, kSky.z, 0.55f));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, kTextDim);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, kNavy2);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, kNavy3);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, kOrangeDeep);
    ImGui::PushStyleColor(ImGuiCol_Tab, kNavy2);
    ImGui::PushStyleColor(ImGuiCol_TabHovered, kNavy3);
    ImGui::PushStyleColor(ImGuiCol_TabSelected, kOrange);
    ImGui::PushStyleColor(ImGuiCol_Button, kOrange);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kOrangeHot);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kOrangeDeep);
    ImGui::PushStyleColor(ImGuiCol_Header, kOrange);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, kOrangeHot);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, kOrangeDeep);
    ImGui::PushStyleColor(ImGuiCol_CheckMark, kOrange);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, kOrange);
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, kOrangeHot);
    ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(kSky.x, kSky.y, kSky.z, 0.40f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.04f, 0.11f, 0.22f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, ImVec4(1.0f, 1.0f, 1.0f, 0.03f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, kNavy3);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, kOrangeDeep);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, kOrange);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, kIce);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.02f, 0.06f, 0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 3.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 3.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, 3.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(32.0f * s, 22.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f * s, 9.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(14.0f * s, 12.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(10.0f * s, 8.0f * s));
}

// A slanted band: the banner and tabs' shape (top edge longer, sloping right side).
void Slant(ImDrawList *dl, ImVec2 a, ImVec2 b, float slant, ImU32 col) {
    dl->AddQuadFilled(ImVec2(a.x, a.y), ImVec2(b.x + slant, a.y), ImVec2(b.x, b.y), ImVec2(a.x - slant, b.y), col);
}

// The row of the setting being pointed at or moved to gets the orange bar,
// as the game's own menus highlight theirs.
void RowFocus() {
    if (ImGui::IsItemHovered() || ImGui::IsItemFocused() || ImGui::IsItemActive())
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, Col(kOrange, 0.88f));
}

constexpr int kStyleColors = 28;
constexpr int kStyleVars = 10;

void PopStyle() {
    ImGui::PopStyleVar(kStyleVars);
    ImGui::PopStyleColor(kStyleColors);
}

// A settings row: name and a short explanation on the left, the control on the right.
void Row(const char *label, const char *help) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (help) {
        ImGui::PushStyleColor(ImGuiCol_Text, kTextDim);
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
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) return false;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.52f);
    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch, 0.48f);
    return true;
}

// A drop-down over choices; fits(value) = false greys a choice out.
template <size_t N>
bool Combo(const char *id, int *value, const Choice (&choices)[N], bool (*fits)(int) = nullptr) {
    const char *preview = "";
    for (const Choice &c : choices)
        if (c.value == *value) preview = c.label;
    bool changed = false;
    if (ImGui::BeginCombo(id, preview)) {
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
    RowFocus();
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
    ImGui::EndTable();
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
    ImGui::EndTable();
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
    ImGui::EndTable();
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
        ImGui::EndTable();
    }
    ImGui::PushStyleColor(ImGuiCol_Text, kTextDim);
    ImGui::TextWrapped("Controllers work as they are. Back + Start (or F1) opens this menu.");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, kSky);
    ImGui::PushFont(g_title, kTabSize);
    ImGui::SeparatorText("KEYBOARD");
    ImGui::PopFont();
    ImGui::PopStyleColor();
    if (!ImGui::BeginTable("##keys", 4, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_RowBg))
        return;
    // Two key / control pairs per line.
    for (size_t i = 0; i < xbox_key_map_count; ++i) {
        if (i % 2 == 0) ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(xbox_key_map[i].keys);
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", xbox_key_map[i].guest);
    }
    ImGui::EndTable();
}

void DrawQuitConfirm() {
    const ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("##quit_confirm", nullptr,
                                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_AlwaysAutoResize))
        return;
    ImGui::TextUnformatted("Quit SSX 3?");
    ImGui::TextDisabled("Progress since the last save is lost.");
    ImGui::Spacing();
    if (ImGui::Button("Quit game") && g_quit) g_quit();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void DrawMenu() {
    const ImGuiIO &io = ImGui::GetIO();
    const float s = UiScale();
    ImGui::GetStyle().FontScaleMain = s;
    PushStyle(s);

    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(1180.0f * s, io.DisplaySize.x * 0.96f), 0.0f), ImGuiCond_Always);
    ImGui::Begin("##ssx3_settings", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoSavedSettings);

    // Header: a slanted orange banner across the top, the close hint at its right.
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const float ww = ImGui::GetWindowWidth();
    const float bh = kTitleSize * s * 1.35f;
    Slant(dl, wp, ImVec2(wp.x + ww * 0.62f, wp.y + bh), bh * 0.45f, Col(kOrange));
    dl->AddRectFilled(ImVec2(wp.x, wp.y + bh), ImVec2(wp.x + ww, wp.y + bh + 3.0f * s), Col(kSky, 0.8f));
    ImGui::SetCursorPosY((bh - kTitleSize * s) * 0.5f);
    ImGui::PushFont(g_title, kTitleSize);
    ImGui::TextUnformatted("SSX 3  SETTINGS");
    ImGui::PopFont();
    const char *hint = "F1 / Esc  \xC2\xB7  Back + Start";
    ImGui::PushFont(g_help, kHelpSize);
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(hint).x);
    ImGui::SetCursorPosY((bh - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::TextDisabled("%s", hint);
    ImGui::PopFont();
    ImGui::SetCursorPosY(bh + 18.0f * s);

    // Tabs: slanted, the open one orange. LB / RB switch them on a controller.
    const int tabs = int(std::size(kTabs));
    ImGui::PushFont(g_title, kTabSize);
    for (int i = 0; i < tabs; ++i) {
        char id[16];
        snprintf(id, sizeof id, "##tab%d", i);
        const ImVec2 text = ImGui::CalcTextSize(kTabs[i]);
        const ImVec2 size(text.x + 44.0f * s, text.y + 14.0f * s);
        if (i) ImGui::SameLine(0.0f, 10.0f * s);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton(id, size)) g_tab = i;
        const bool on = g_tab == i, hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        Slant(dl, at, ImVec2(at.x + size.x - 8.0f * s, at.y + size.y), 8.0f * s,
              on ? Col(kOrange) : hot ? Col(kNavy3) : Col(kNavy2));
        dl->AddText(ImVec2(at.x + 22.0f * s, at.y + 7.0f * s), on ? Col(kText) : Col(kTextDim), kTabs[i]);
    }
    ImGui::PopFont();
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) g_tab = (g_tab + tabs - 1) % tabs;
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) g_tab = (g_tab + 1) % tabs;
    const float pad = ImGui::GetStyle().WindowPadding.x, line = ImGui::GetCursorScreenPos().y;
    dl->AddRectFilled(ImVec2(wp.x + pad, line), ImVec2(wp.x + ww - pad, line + 3.0f * s), Col(kOrange));
    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
    // Every tab the same height, so the window keeps its size between tabs.
    const ImGuiStyle &style = ImGui::GetStyle();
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

    // Footer: the note left, Quit game right.
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::AlignTextToFramePadding();
    if (g_restart_needed)
        ImGui::TextColored(kWarn, "Some changes apply after a restart.");
    else
        ImGui::TextDisabled("Changes are saved automatically.");
    float button = ImGui::CalcTextSize("Quit game").x + style.FramePadding.x * 2.0f;
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - button);
    if (ImGui::Button("Quit game")) ImGui::OpenPopup("##quit_confirm");
    DrawQuitConfirm();

    bool close = ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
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
    bool held = back && start;
    if (held && !g_chord_held) SetOpen(!g_open);
    g_chord_held = held;
    // Closed with the pair: the game gets the pad back once both are up, so it
    // does not take them for its own Back and Start.
    if (!g_open) xbox_InputSetBlocked(back || start ? (g_release_wait ? 1 : 0) : 0);
    if (!back && !start) g_release_wait = false;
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
    g_body = load("segoeuib.ttf", kBodySize);
    g_help = load("segoeui.ttf", kHelpSize);
    g_title = load("seguibli.ttf", kTitleSize);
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
