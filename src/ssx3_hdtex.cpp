// ssx3_hdtex.cpp -- HD texture packs.
//
// Pictures in <saves folder>\textures (any subfolder) replace the game's textures:
//  - named after the texture they replace: anything, then its 16-digit key, e.g.
//    "snow_256x256_0C_1A2B3C4D5E6F7A8B.png" (PNG, JPEG, BMP through Windows' image
//    codecs; PNG through libpng on Linux; DDS in BC7). F1 > Graphics > Dump textures saves every texture the
//    game uses, once, as <w>x<h>_<format>_<key>.png in <saves folder>\textures-dump.
//  - a PCSX2 pack of the PS2 release (DDS in BC7, named by PS2 texture hashes that
//    mean nothing here): each Xbox texture is matched to the picture that looks
//    like it, once; the matches are kept in textures\pcsx2-matches.txt. PS2 alpha
//    is half the Xbox's (128 is opaque), so it is doubled in the BC7 blocks.
#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#else
#include <png.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "bc7.h"

extern "C" {
#include "nv2a_vk.h"
#include "ssx3_settings.h"
#include "ssx3_host.h"
}

#ifdef _WIN32
using Microsoft::WRL::ComPtr;
#define SEEK64 _fseeki64
#define TELL64 _ftelli64
#else
#define SEEK64 fseeko
#define TELL64 ftello
#endif
namespace fs = std::filesystem;

namespace {

fs::path g_pack_dir, g_dump_dir;
std::unordered_map<uint64_t, fs::path> g_pack;   // key -> file
std::unordered_set<uint64_t> g_dumped;
bool g_ready;

FILE *Open(const fs::path &p, const char *mode) {
#ifdef _WIN32
    wchar_t m[8];
    size_t i = 0;
    for (; mode[i] && i < 7; ++i) m[i] = wchar_t(mode[i]);
    m[i] = 0;
    return _wfopen(p.c_str(), m);
#else
    return fopen(p.c_str(), mode);
#endif
}

// A path as UTF-8 (the logs, the match list, the index).
std::string U8(const fs::path &p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

// ---- DDS (BC7) ---------------------------------------------------------------

struct Dds {
    uint32_t w = 0, h = 0, levels = 0;
    uint32_t data = 0;   // offset of level 0
};

uint32_t LevelBytes(uint32_t w, uint32_t h) { return (w + 3) / 4 * ((h + 3) / 4) * 16; }

// A DX10 DDS in BC7 (UNORM or SRGB), its levels cut to what the file holds.
bool DdsInfo(FILE *f, uint64_t file_bytes, Dds *d) {
    uint8_t h[148];
    if (fread(h, 1, sizeof h, f) != sizeof h || memcmp(h, "DDS ", 4) != 0 || memcmp(h + 84, "DX10", 4) != 0)
        return false;
    uint32_t dxgi;
    memcpy(&d->h, h + 12, 4);
    memcpy(&d->w, h + 16, 4);
    memcpy(&d->levels, h + 28, 4);
    memcpy(&dxgi, h + 128, 4);
    if ((dxgi != 98 && dxgi != 99) || !d->w || !d->h || d->w > 4096 || d->h > 4096) return false;
    d->data = 148;
    uint64_t at = d->data;
    uint32_t n = 0, lw = d->w, lh = d->h;
    for (; n < std::max(1u, d->levels); ++n) {
        if (at + LevelBytes(lw, lh) > file_bytes) break;
        at += LevelBytes(lw, lh);
        lw = std::max(1u, lw / 2);
        lh = std::max(1u, lh / 2);
    }
    d->levels = n;
    return n > 0;
}

// The first level whose larger side is at most `want`, decoded to RGBA (alpha x2 if ps2).
bool DdsSmall(const fs::path &path, uint32_t want, bool ps2, uint32_t *w, uint32_t *h,
              std::vector<uint8_t> *rgba) {
    FILE *f = Open(path, "rb");
    if (!f) return false;
    Dds d;
    SEEK64(f, 0, SEEK_END);
    const uint64_t bytes = uint64_t(TELL64(f));
    SEEK64(f, 0, SEEK_SET);
    bool ok = DdsInfo(f, bytes, &d);
    if (ok) {
        uint64_t at = d.data;
        uint32_t lw = d.w, lh = d.h, l = 0;
        for (; l + 1 < d.levels && std::max(lw, lh) > want; ++l) {
            at += LevelBytes(lw, lh);
            lw = std::max(1u, lw / 2);
            lh = std::max(1u, lh / 2);
        }
        std::vector<uint8_t> blocks(LevelBytes(lw, lh));
        ok = SEEK64(f, int64_t(at), SEEK_SET) == 0 && fread(blocks.data(), 1, blocks.size(), f) == blocks.size();
        if (ok) {
            const uint32_t bw = (lw + 3) / 4;
            rgba->assign(size_t(lw) * lh * 4, 0);
            for (size_t k = 0; k < blocks.size() / 16; ++k) {
                uint8_t px[16][4];
                bc7::Decode(&blocks[k * 16], px);
                for (int i = 0; i < 16; ++i) {
                    const uint32_t x = uint32_t(k % bw) * 4 + i % 4, y = uint32_t(k / bw) * 4 + i / 4;
                    if (x >= lw || y >= lh) continue;
                    uint8_t *o = &(*rgba)[(size_t(y) * lw + x) * 4];
                    memcpy(o, px[i], 4);
                    if (ps2) o[3] = uint8_t(std::min(255, 2 * o[3]));
                }
            }
            *w = lw;
            *h = lh;
        }
    }
    fclose(f);
    return ok;
}

// The whole file's levels, for the renderer (alpha x2 if ps2, 255 if opaque).
bool DdsLoad(const fs::path &path, bool ps2, bool opaque, Nv2aVkTexPicture *out) {
    FILE *f = Open(path, "rb");
    if (!f) return false;
    Dds d;
    SEEK64(f, 0, SEEK_END);
    const uint64_t bytes = uint64_t(TELL64(f));
    SEEK64(f, 0, SEEK_SET);
    bool ok = DdsInfo(f, bytes, &d);
    uint8_t *data = nullptr;
    size_t n = 0;
    if (ok) {
        uint32_t lw = d.w, lh = d.h;
        for (uint32_t l = 0; l < d.levels; ++l) {
            n += LevelBytes(lw, lh);
            lw = std::max(1u, lw / 2);
            lh = std::max(1u, lh / 2);
        }
        data = static_cast<uint8_t *>(malloc(n));
        ok = data && SEEK64(f, d.data, SEEK_SET) == 0 && fread(data, 1, n, f) == n;
    }
    fclose(f);
    if (!ok) { free(data); return false; }
    if (opaque)
        for (size_t k = 0; k < n; k += 16) bc7::OpaqueAlpha(data + k);
    else if (ps2)
        for (size_t k = 0; k < n; k += 16) bc7::DoubleAlpha(data + k);
    out->w = d.w;
    out->h = d.h;
    out->levels = d.levels;
    out->bc7 = 1;
    out->data = data;
    return true;
}

// ---- PNG and the rest (WIC on Windows, libpng on Linux) -------------------------

#ifdef _WIN32
// Called on the render thread only (the texture hooks), so one factory per thread.
IWICImagingFactory *Wic() {
    thread_local ComPtr<IWICImagingFactory> f;
    if (!f) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // already set up: fine either way
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    }
    return f.Get();
}

bool ImageLoad(const fs::path &path, Nv2aVkTexPicture *out) {
    IWICImagingFactory *f = Wic();
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    UINT iw = 0, ih = 0;
    uint32_t *px = nullptr;
    if (f && SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                    WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(f->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr,
                                   0.0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(conv->GetSize(&iw, &ih)) && iw && ih && iw <= 4096 && ih <= 4096 &&
        (px = static_cast<uint32_t *>(malloc(size_t(iw) * ih * 4))) != nullptr &&
        SUCCEEDED(conv->CopyPixels(nullptr, iw * 4, iw * ih * 4, reinterpret_cast<BYTE *>(px)))) {
        out->w = iw;
        out->h = ih;
        out->levels = 1;
        out->bc7 = 0;
        out->data = px;
        return true;
    }
    free(px);
    return false;
}
#else
bool ImageLoad(const fs::path &path, Nv2aVkTexPicture *out) {
    png_image im;
    memset(&im, 0, sizeof im);
    im.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&im, path.c_str()))
        return false;
    im.format = PNG_FORMAT_BGRA;
    void *px = nullptr;
    if (im.width && im.height && im.width <= 4096 && im.height <= 4096 &&
        (px = malloc(PNG_IMAGE_SIZE(im))) != nullptr && png_image_finish_read(&im, nullptr, px, 0, nullptr)) {
        out->w = im.width;
        out->h = im.height;
        out->levels = 1;
        out->bc7 = 0;
        out->data = px;
        return true;
    }
    png_image_free(&im);
    free(px);
    return false;
}
#endif

bool IsDds(const fs::path &path) {
    std::string e = U8(path.extension());
    for (char &c : e) c = char(tolower(static_cast<unsigned char>(c)));
    return e == ".dds";
}

bool Load(const fs::path &path, bool ps2, Nv2aVkTexPicture *out, bool opaque = false) {
    const bool ok = IsDds(path) ? DdsLoad(path, ps2, opaque, out) : ImageLoad(path, out);
    if (ok && opaque && !out->bc7)
        for (size_t k = 0; k < size_t(out->w) * out->h; ++k) static_cast<uint8_t *>(out->data)[k * 4 + 3] = 255;
    if (!ok) fprintf(stderr, "[HDTEX] can't read %s (or over 4096 a side): the game's own texture\n", U8(path).c_str());
    return ok;
}

// ---- PCSX2 packs: matched by look ---------------------------------------------

constexpr int kSmall = 8, kBig = 32;   // thumbnail sizes: all candidates, then the close ones
constexpr float kAccept = 9.0f;        // 0..255 per channel; right matches measured 1-8, wrong ones 10+

struct Thumb { std::vector<float> px; };   // N x N RGBA

// w x h RGBA bytes -> N x N box averages.
void MakeThumb(const uint8_t *rgba, uint32_t w, uint32_t h, int N, Thumb *t) {
    t->px.assign(size_t(N) * N * 4, 0.0f);
    for (int ty = 0; ty < N; ++ty)
        for (int tx = 0; tx < N; ++tx) {
            const uint32_t x0 = tx * w / N, x1 = std::max(x0 + 1, (tx + 1) * w / N);
            const uint32_t y0 = ty * h / N, y1 = std::max(y0 + 1, (ty + 1) * h / N);
            float s[4] = {};
            for (uint32_t y = y0; y < y1; ++y)
                for (uint32_t x = x0; x < x1; ++x)
                    for (int c = 0; c < 4; ++c) s[c] += rgba[(size_t(y) * w + x) * 4 + c];
            const float n = float((x1 - x0) * (y1 - y0));
            for (int c = 0; c < 4; ++c) t->px[(size_t(ty) * N + tx) * 4 + c] = s[c] / n;
        }
}

// a against a rounded thumbnail (the index keeps the big ones as bytes)
// Contrast: the spread of a thumbnail's brightness (RGBA, floats or bytes).
template <typename T>
float Contrast(const T *px, size_t n) {
    double s = 0, q = 0;
    for (size_t i = 0; i < n; i += 4) {
        const double l = 0.3 * px[i] + 0.59 * px[i + 1] + 0.11 * px[i + 2];
        s += l;
        q += l * l;
    }
    const double m = s / double(n / 4);
    return float(std::sqrt(std::max(0.0, q / double(n / 4) - m * m)));
}

float Dist(const Thumb &a, const std::vector<uint8_t> &b) {
    float s = 0;
    for (size_t i = 0; i < a.px.size(); i += 4)
        s += std::fabs(a.px[i] - b[i]) + std::fabs(a.px[i + 1] - b[i + 1]) + std::fabs(a.px[i + 2] - b[i + 2]) +
             0.5f * std::fabs(a.px[i + 3] - b[i + 3]);
    return s / float(a.px.size() / 4) / 3.5f;
}

float Dist(const Thumb &a, const Thumb &b) {
    float s = 0;
    for (size_t i = 0; i < a.px.size(); i += 4)
        s += std::fabs(a.px[i] - b.px[i]) + std::fabs(a.px[i + 1] - b.px[i + 1]) +
             std::fabs(a.px[i + 2] - b.px[i + 2]) + 0.5f * std::fabs(a.px[i + 3] - b.px[i + 3]);
    return s / float(a.px.size() / 4) / 3.5f;
}

// Is the picture (big thumbnail t) the texture's (b) in its layout too, not only on average? Two
// tests, measured on a course's 182 matches:
//  - where it is light and dark: the correlation of the two brightness maps. Right matches 0.55
//    and up; snow with ski tracks, ripples or rocks matched to plain snow, and a lightmap (black,
//    one lit corner) matched to a black picture -- its slope went black -- 0.13 at most. A texture
//    with no layout of its own (spread under 1) has nothing to compare.
//  - the worst of 8 x 8 regions: right matches 27 at most, a lightmap matched to another one's
//    lit corners 48.
constexpr float kMinCorr = 0.4f, kFlatSpread = 1.0f, kWorstRegion = 30.0f;
bool SameLayout(const Thumb &b, const std::vector<uint8_t> &t) {
    constexpr int N = kBig * kBig, R = kBig / kSmall;
    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
    float reg[kSmall * kSmall][3] = {};
    for (int i = 0; i < N; ++i) {
        const float *p = &b.px[size_t(i) * 4];
        const uint8_t *q = &t[size_t(i) * 4];
        const double la = 0.3 * p[0] + 0.59 * p[1] + 0.11 * p[2], lb = 0.3 * q[0] + 0.59 * q[1] + 0.11 * q[2];
        sa += la; sb += lb; saa += la * la; sbb += lb * lb; sab += la * lb;
        float *r = reg[(i / kBig / R) * kSmall + (i % kBig) / R];
        for (int c = 0; c < 3; ++c) r[c] += p[c] - float(q[c]);
    }
    for (const auto &r : reg)
        if ((std::fabs(r[0]) + std::fabs(r[1]) + std::fabs(r[2])) / float(3 * R * R) >= kWorstRegion) return false;
    const double va = saa / N - sa / N * (sa / N), vb = sbb / N - sb / N * (sb / N);
    if (va < double(kFlatSpread) * kFlatSpread) return true;
    if (vb <= 1e-6) return false;
    return (sab / N - sa / N * (sb / N)) / std::sqrt(va * vb) >= double(kMinCorr);
}

struct Candidate {
    fs::path path;
    uint32_t w, h;
    Thumb t8;
    std::vector<uint8_t> t32;   // kBig x kBig RGBA, rounded
};
std::vector<Candidate> g_cands;
std::unordered_map<uint64_t, int> g_matched;   // key -> candidate, -1 none
fs::path g_match_file;
std::string g_pack_sig;

// Appended as it goes; the file stays open (opening it for each line cost milliseconds).
void RecordMatch(uint64_t key, int c) {
    static FILE *f = Open(g_match_file, "ab");
    g_matched[key] = c;
    if (!f) return;
    if (c >= 0)
        fprintf(f, "%016llX %s\n", (unsigned long long)key, U8(g_cands[c].path.lexically_relative(g_pack_dir)).c_str());
    else
        fprintf(f, "%016llX -\n", (unsigned long long)key);
    fflush(f);
}

int Match(uint32_t w, uint32_t h, const uint32_t *bgra) {
    if (w < 32 || h < 32 || !bgra) return -1;   // too little to tell textures apart
    // the big thumbnail in one pass over the texture (w, h: powers of two, so kBig cells
    // are whole blocks), the small one from it
    Thumb s, b;
    b.px.assign(size_t(kBig) * kBig * 4, 0.0f);
    const uint32_t cw = w / kBig, ch = h / kBig;
    for (uint32_t y = 0; y < h; ++y) {
        const uint32_t *row = bgra + size_t(y) * w;
        float *cells = &b.px[size_t(y / ch) * kBig * 4];
        for (uint32_t x = 0; x < w; ++x) {
            const uint32_t p = row[x];
            float *o = cells + (x / cw) * 4;
            o[0] += float(p >> 16 & 255);
            o[1] += float(p >> 8 & 255);
            o[2] += float(p & 255);
            o[3] += float(p >> 24);
        }
    }
    for (float &v : b.px) v /= float(cw * ch);
    s.px.assign(size_t(kSmall) * kSmall * 4, 0.0f);
    constexpr int r = kBig / kSmall;
    for (int y = 0; y < kBig; ++y)
        for (int x = 0; x < kBig; ++x)
            for (int c = 0; c < 4; ++c)
                s.px[(size_t(y / r) * kSmall + x / r) * 4 + c] += b.px[(size_t(y) * kBig + x) * 4 + c] / float(r * r);
    std::vector<std::pair<float, int>> close;
    for (int i = 0; i < int(g_cands.size()); ++i)
        if (uint64_t(g_cands[i].w) * h == uint64_t(g_cands[i].h) * w)   // same shape
            close.emplace_back(Dist(s, g_cands[i].t8), i);
    if (close.empty()) return -1;
    std::sort(close.begin(), close.end());
    const float best = close[0].first;
    int pick = -1;
    float pick_d = kAccept;
    // A picture with far more contrast than the texture is not it, however close the average: a flat
    // dark menu panel matched a few horns on black (2.0: right matches measured 1.0 at most, that 4.6).
    const float xc = Contrast(b.px.data(), b.px.size()) + 4.0f;
    for (size_t k = 0; k < close.size() && k < 8 && close[k].first <= best + 3.0f; ++k) {
        const std::vector<uint8_t> &t = g_cands[close[k].second].t32;
        const float d = Dist(b, t);
        if (d <= pick_d && Contrast(t.data(), t.size()) <= 2.0f * xc && SameLayout(b, t)) {
            pick_d = d;
            pick = close[k].second;
        }
    }
    return pick;
}

// UTF-8 lines (a byte order mark from older versions is skipped).
void LoadMatches() {
    FILE *f = Open(g_match_file, "rb");
    if (!f) return;
    std::unordered_map<std::string, int> by_rel;
    for (int i = 0; i < int(g_cands.size()); ++i)
        by_rel[U8(g_cands[i].path.lexically_relative(g_pack_dir))] = i;
    char line[2048];
    bool sig_ok = false, first = true;
    while (fgets(line, int(sizeof line), f)) {
        std::string s(line);
        if (first && s.rfind("\xEF\xBB\xBF", 0) == 0) s.erase(0, 3);
        first = false;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (s.rfind("# pack ", 0) == 0) {
            sig_ok = s.substr(7) == g_pack_sig;
            continue;
        }
        if (!sig_ok || s.size() < 18) continue;
        const uint64_t key = strtoull(s.substr(0, 16).c_str(), nullptr, 16);
        const std::string rel = s.substr(17);
        if (rel == "-") g_matched[key] = -1;
        else if (auto it = by_rel.find(rel); it != by_rel.end()) g_matched[key] = it->second;
    }
    fclose(f);
    if (!sig_ok) g_matched.clear();
}

// ---- the hooks ------------------------------------------------------------------

int Replace(uint64_t key, uint32_t color, uint32_t w, uint32_t h, const uint32_t *(*pixels)(void),
            Nv2aVkTexPicture *out) {
    (void)color;
    if (auto it = g_pack.find(key); it != g_pack.end()) {
        if (Load(it->second, false, out)) return 1;
        g_pack.erase(it);   // not tried again
        return 0;
    }
    if (g_cands.empty()) return 0;
    auto m = g_matched.find(key);
    const int c = m != g_matched.end() ? m->second : Match(w, h, pixels());
    if (m == g_matched.end()) RecordMatch(key, c);
    // The game's own texture without transparency: so is the picture. The PS2 release cut some
    // edges out (the snow trench's sides), and the ground the game covers with it showed black.
    bool opaque = false;
    if (c >= 0)
        if (const uint32_t *px = pixels()) {
            opaque = true;
            for (size_t k = 0; k < size_t(w) * h && opaque; ++k) opaque = px[k] >> 24 == 255;
        }
    const bool ok = c >= 0 && Load(g_cands[c].path, true, out, opaque);
    if (ok) return 1;
    if (c >= 0) g_matched[key] = -1;
    return 0;
}

void Dump(uint64_t key, uint32_t color, uint32_t w, uint32_t h, const uint32_t *px) {
    if (!g_dumped.insert(key).second) return;
    char name[64];
    snprintf(name, sizeof name, "%ux%u_%02X_%016llX.png", w, h, color, (unsigned long long)key);
    const fs::path file = g_dump_dir / name;
    std::error_code ec;
    if (fs::exists(file, ec)) return;   // from an earlier run
    fs::create_directories(g_dump_dir, ec);
#ifdef _WIN32
    const wchar_t *path = file.c_str();
    IWICImagingFactory *f = Wic();
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    bool ok = f && SUCCEEDED(f->CreateStream(&stream)) &&
              SUCCEEDED(stream->InitializeFromFilename(path, GENERIC_WRITE)) &&
              SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
              SUCCEEDED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
              SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
              SUCCEEDED(frame->SetSize(w, h)) && SUCCEEDED(frame->SetPixelFormat(&fmt)) &&
              IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA) &&
              SUCCEEDED(frame->WritePixels(h, w * 4, w * h * 4, (BYTE *)px)) && SUCCEEDED(frame->Commit()) &&
              SUCCEEDED(enc->Commit());
    if (!ok) {
        stream.Reset();
        DeleteFileW(path);
    }
#else
    png_image im;
    memset(&im, 0, sizeof im);
    im.version = PNG_IMAGE_VERSION;
    im.width = w;
    im.height = h;
    im.format = PNG_FORMAT_BGRA;
    const bool ok = png_image_write_to_file(&im, file.c_str(), 0, px, 0, nullptr) != 0;
    if (!ok) fs::remove(file, ec);
#endif
    if (!ok) fprintf(stderr, "[HDTEX] can't write %s\n", U8(file).c_str());
}

// The key at the end of a file name ("..._1A2B3C4D5E6F7A8B"), or false.
bool KeyOf(const std::string &stem, uint64_t *key) {
    if (stem.size() < 16) return false;
    uint64_t k = 0;
    for (size_t i = stem.size() - 16; i < stem.size(); ++i) {
        const char c = stem[i];
        const int d = c >= '0' && c <= '9' ? c - '0'
                    : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        k = k << 4 | uint64_t(d);
    }
    *key = k;
    return true;
}

}  // namespace

extern "C" void ssx3_hdtex_apply(void) {
    if (!g_ready) return;
    const bool any = !g_pack.empty() || !g_cands.empty();
    nv2a_vk_set_texture_hooks(g_ssx3_settings.hd_textures && any ? Replace : nullptr,
                              g_ssx3_settings.dump_textures ? Dump : nullptr);
}

// user_dir: the saves folder (main.c). Indexes the pack once: a pack added
// later counts from the next start.
extern "C" void ssx3_hdtex_init(const char *user_dir_utf8) {
    const fs::path user_dir = fs::u8path(user_dir_utf8);
    g_pack_dir = user_dir / "textures";
    g_dump_dir = user_dir / "textures-dump";
    g_match_file = g_pack_dir / "pcsx2-matches.txt";
    {
        std::error_code ec;
        fs::create_directories(g_pack_dir, ec);   // so it is there to drop a pack into
    }
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t cand_bytes = 0;
    if (g_ssx3_settings.hd_textures) {
        std::error_code ec;
        std::vector<fs::path> files;
        for (fs::recursive_directory_iterator it(g_pack_dir, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec)) files.push_back(it->path());
        std::sort(files.begin(), files.end());   // the same candidate order every start
        // The thumbnails of the last start (pcsx2-index.bin): opening 1600 files
        // takes seconds on a cold disk, one file doesn't. Paths as UTF-8 (I3; I2 had UTF-16).
        struct Known { uint64_t bytes, time; uint32_t w, h; std::vector<float> t8; std::vector<uint8_t> t32; };
        std::unordered_map<std::string, Known> known;
        const fs::path index_file = g_pack_dir / "pcsx2-index.bin";
        if (FILE *f = Open(index_file, "rb")) {
            char magic[8];
            uint32_t n = 0;
            if (fread(magic, 1, 8, f) == 8 && memcmp(magic, "SSX3HDI3", 8) == 0 && fread(&n, 4, 1, f) == 1)
                for (uint32_t i = 0; i < n; ++i) {
                    uint16_t len;
                    Known k;
                    std::string rel;
                    if (fread(&len, 2, 1, f) != 1) break;
                    rel.resize(len);
                    k.t8.resize(kSmall * kSmall * 4);
                    k.t32.resize(kBig * kBig * 4);
                    if (fread(rel.data(), 1, len, f) != len || fread(&k.bytes, 8, 1, f) != 1 ||
                        fread(&k.time, 8, 1, f) != 1 || fread(&k.w, 4, 1, f) != 1 || fread(&k.h, 4, 1, f) != 1 ||
                        fread(k.t8.data(), 4, k.t8.size(), f) != k.t8.size() ||
                        fread(k.t32.data(), 1, k.t32.size(), f) != k.t32.size())
                        break;
                    known.emplace(std::move(rel), std::move(k));
                }
            fclose(f);
        }
        bool index_stale = false;
        std::vector<std::pair<std::string, Known>> index;
        for (const fs::path &p : files) {
            uint64_t key;
            if (KeyOf(U8(p.stem()), &key)) {
                g_pack.emplace(key, p);   // the first one found wins
            } else if (IsDds(p)) {
                const std::string rel = U8(p.lexically_relative(g_pack_dir));
                Known k;
                k.bytes = fs::file_size(p, ec);
                k.time = uint64_t(fs::last_write_time(p, ec).time_since_epoch().count());
                auto it = known.find(rel);
                if (it != known.end() && it->second.bytes == k.bytes && it->second.time == k.time) {
                    k = it->second;
                } else {
                    index_stale = true;
                    std::vector<uint8_t> px;
                    uint32_t lw, lh;
                    FILE *f = Open(p, "rb");
                    Dds d;
                    const bool ok = f && DdsInfo(f, k.bytes, &d);
                    if (f) fclose(f);
                    if (!ok || !DdsSmall(p, kBig, true, &lw, &lh, &px)) continue;
                    Thumb t, big;
                    MakeThumb(px.data(), lw, lh, kSmall, &t);
                    MakeThumb(px.data(), lw, lh, kBig, &big);
                    k.w = d.w;
                    k.h = d.h;
                    k.t8 = std::move(t.px);
                    k.t32.resize(big.px.size());
                    for (size_t i = 0; i < big.px.size(); ++i) k.t32[i] = uint8_t(big.px[i] + 0.5f);
                }
                Candidate c;
                c.path = p;
                c.w = k.w;
                c.h = k.h;
                c.t8.px = k.t8;
                c.t32 = k.t32;
                g_cands.push_back(std::move(c));
                cand_bytes += k.bytes;
                index.emplace_back(rel, std::move(k));
            }
        }
        if (index_stale || index.size() != known.size()) {
            if (FILE *f = Open(index_file, "wb")) {
                const uint32_t n = uint32_t(index.size());
                fwrite("SSX3HDI3", 1, 8, f);
                fwrite(&n, 4, 1, f);
                for (const auto &[rel, k] : index) {
                    const uint16_t len = uint16_t(rel.size());
                    fwrite(&len, 2, 1, f);
                    fwrite(rel.data(), 1, len, f);
                    fwrite(&k.bytes, 8, 1, f);
                    fwrite(&k.time, 8, 1, f);
                    fwrite(&k.w, 4, 1, f);
                    fwrite(&k.h, 4, 1, f);
                    fwrite(k.t8.data(), 4, k.t8.size(), f);
                    fwrite(k.t32.data(), 1, k.t32.size(), f);
                }
                fclose(f);
            }
        }
    }
    // "m3": the matcher (a change in how it decides starts the matches over)
    g_pack_sig = "m3 " + std::to_string(g_cands.size()) + " " + std::to_string(cand_bytes);
    if (!g_cands.empty()) {
        LoadMatches();
        if (g_matched.empty())   // new or changed pack: matches start over
            if (FILE *f = Open(g_match_file, "wb")) {
                fprintf(f, "# pack %s\n", g_pack_sig.c_str());
                fclose(f);
            }
    }
    fprintf(stderr, "[HDTEX] %zu named and %zu PCSX2 replacement textures (%zu matches known) in %s, %lld ms\n",
            g_pack.size(), g_cands.size(), g_matched.size(), U8(g_pack_dir).c_str(),
            (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    // HD pictures are held uncompressed: past the renderer's usual 256 MB it
    // would drop textures still in use and read them from disk again mid-race.
    // ponytail: a fixed 1 GB; scale with the GPU's memory if 2 GB cards run short.
    if ((!g_pack.empty() || !g_cands.empty()) && g_ssx3_settings.hd_textures && !getenv("RECOMP_GL_TEX_MB"))
        ssx3_setenv("RECOMP_GL_TEX_MB", "1024");
    g_ready = true;
    ssx3_hdtex_apply();
}
