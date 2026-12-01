// ssx3_hdtex.cpp -- HD texture packs.
//
// Pictures in <saves folder>\textures (any subfolder; PNG, JPEG, BMP:
// what Windows' own image codecs read) replace the game's textures. Each
// is named after the texture it replaces: anything, then its 16-digit key,
// e.g. "snow_256x256_0C_1A2B3C4D5E6F7A8B.png". F1 > Graphics > Dump textures
// saves every texture the game uses, once, as <w>x<h>_<format>_<key>.png in
// <saves folder>\textures-dump: the names a pack uses.
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>

extern "C" {
#include "nv2a_vk.h"
#include "ssx3_settings.h"
}

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

std::wstring g_pack_dir, g_dump_dir;
std::unordered_map<uint64_t, std::wstring> g_pack;   // key -> file
std::unordered_set<uint64_t> g_dumped;
bool g_ready;

// Called on the render thread only (the texture hooks), so one factory per thread.
IWICImagingFactory *Wic() {
    thread_local ComPtr<IWICImagingFactory> f;
    if (!f) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // already set up: fine either way
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    }
    return f.Get();
}

// The key at the end of a file name ("..._1A2B3C4D5E6F7A8B"), or false.
bool KeyOf(const std::wstring &stem, uint64_t *key) {
    if (stem.size() < 16) return false;
    uint64_t k = 0;
    for (size_t i = stem.size() - 16; i < stem.size(); ++i) {
        wchar_t c = stem[i];
        int d = c >= L'0' && c <= L'9' ? c - L'0'
              : c >= L'a' && c <= L'f' ? c - L'a' + 10
              : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1;
        if (d < 0) return false;
        k = k << 4 | uint64_t(d);
    }
    *key = k;
    return true;
}

uint32_t *Replace(uint64_t key, uint32_t *w, uint32_t *h) {
    auto it = g_pack.find(key);
    if (it == g_pack.end()) return nullptr;
    IWICImagingFactory *f = Wic();
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    UINT iw = 0, ih = 0;
    uint32_t *px = nullptr;
    if (f && SUCCEEDED(f->CreateDecoderFromFilename(it->second.c_str(), nullptr, GENERIC_READ,
                                                    WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(f->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr,
                                   0.0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(conv->GetSize(&iw, &ih)) && iw && ih && iw <= 4096 && ih <= 4096 &&
        (px = static_cast<uint32_t *>(malloc(size_t(iw) * ih * 4))) != nullptr &&
        SUCCEEDED(conv->CopyPixels(nullptr, iw * 4, iw * ih * 4, reinterpret_cast<BYTE *>(px)))) {
        *w = iw;
        *h = ih;
        return px;
    }
    free(px);
    fprintf(stderr, "[HDTEX] can't read %ls (or over 4096 a side): the game's own texture\n", it->second.c_str());
    g_pack.erase(it);   // not tried again
    return nullptr;
}

void Dump(uint64_t key, uint32_t color, uint32_t w, uint32_t h, const uint32_t *px) {
    if (!g_dumped.insert(key).second) return;
    wchar_t path[MAX_PATH * 2];
    swprintf(path, std::size(path), L"%ls\\%ux%u_%02X_%016llX.png", g_dump_dir.c_str(), w, h, color,
             (unsigned long long)key);
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return;   // from an earlier run
    CreateDirectoryW(g_dump_dir.c_str(), nullptr);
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
        fprintf(stderr, "[HDTEX] can't write %ls\n", path);
    }
}

}  // namespace

extern "C" void ssx3_hdtex_apply(void) {
    if (!g_ready) return;
    nv2a_vk_set_texture_hooks(g_ssx3_settings.hd_textures && !g_pack.empty() ? Replace : nullptr,
                              g_ssx3_settings.dump_textures ? Dump : nullptr);
}

// user_dir: the saves folder (main.c). Indexes the pack once: a pack added
// later counts from the next start.
extern "C" void ssx3_hdtex_init(const wchar_t *user_dir) {
    g_pack_dir = std::wstring(user_dir) + L"\\textures";
    g_dump_dir = std::wstring(user_dir) + L"\\textures-dump";
    CreateDirectoryW(g_pack_dir.c_str(), nullptr);   // so it is there to drop a pack into
    std::error_code ec;
    for (fs::recursive_directory_iterator it(g_pack_dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        uint64_t key;
        if (it->is_regular_file(ec) && KeyOf(it->path().stem().wstring(), &key))
            g_pack.emplace(key, it->path().wstring());   // the first one found wins
    }
    fprintf(stderr, "[HDTEX] %zu replacement textures in %ls\n", g_pack.size(), g_pack_dir.c_str());
    // HD pictures are held uncompressed: past the renderer's usual 256 MB it
    // would drop textures still in use and read them from disk again mid-race.
    // ponytail: a fixed 1 GB; scale with the GPU's memory if 2 GB cards run short.
    if (!g_pack.empty() && g_ssx3_settings.hd_textures && !getenv("RECOMP_GL_TEX_MB"))
        _putenv_s("RECOMP_GL_TEX_MB", "1024");
    g_ready = true;
    ssx3_hdtex_apply();
}
