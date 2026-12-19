// ssx3_ps2save.cpp -- SSX 3 game saves from the PS2 release, made into the port's (Xbox) saves at start.
//
// The PS2 game save (BASLUS-20772-GAM0001 and the like, 39777 bytes) is the same structure the Xbox
// release writes as Data.ssx, which only adds a 20-byte signature at the end. Drop one into
// <saves>/ps2-saves -- the save file itself (from a PCSX2 folder memory card) or a whole PCSX2 memory
// card (.ps2, 8 MB, every SSX 3 game save on it) or a save exported by a PS2 save tool (.psu, any
// region) -- and the next start adds it to the game's saves,
// then moves the file into ps2-saves/imported.
#include "ssx3_host.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

extern "C" void ssx3_ps2save_sign(const uint8_t *data, size_t n, uint8_t sig[20]);   // main.c

namespace {

constexpr size_t kSaveSize = 39777;                    // the game save, PS2 and Xbox alike
constexpr const char *kTitleDir = "4541003c";          // SSX 3's title ID: UDATA/<id>/<save>/

struct Save {
    std::string name;                                  // the profile name, from the save itself
    std::vector<uint8_t> data;
};

uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

// The profile name at the start of a game save: 1 to 15 printable characters, then a zero. Empty: not a save.
std::string profile_name(const std::vector<uint8_t> &d) {
    if (d.size() != kSaveSize) return {};
    std::string name;
    for (size_t i = 0; i < 16; i++) {
        if (!d[i]) return name;
        if (d[i] < 0x20 || d[i] > 0x7E) return {};
        name += (char)d[i];
    }
    return {};
}

// A .psu export (uLaunchELF and others): the save's folder entry, then each file as a 512-byte entry
// followed by its data padded to 1 KB. The game save is the file named like its folder.
std::vector<Save> psu_saves(const std::vector<uint8_t> &d) {
    std::vector<Save> out;
    if (d.size() < 512 || (u16(&d[0]) & 0x8020) != 0x8020) return out;
    const std::string dir((const char *)&d[0x40], strnlen((const char *)&d[0x40], 32));
    for (size_t o = 512; o + 512 <= d.size();) {
        const uint8_t *e = &d[o];
        const uint32_t size = u32(e + 4);
        const bool file = (u16(e) & 0x8010) == 0x8010;
        o += 512;
        if (!file) continue;
        if (size == kSaveSize && o + size <= d.size() &&
            std::string((const char *)e + 0x40, strnlen((const char *)e + 0x40, 32)) == dir) {
            Save s{{}, std::vector<uint8_t>(d.begin() + o, d.begin() + o + size)};
            if (!(s.name = profile_name(s.data)).empty()) out.push_back(std::move(s));
        }
        o += (size + 1023) / 1024 * 1024;
    }
    return out;
}

// A PCSX2 memory card (the PS2's own format; with or without the 16 spare bytes after each page).
class Card {
public:
    explicit Card(std::vector<uint8_t> image) : d_(std::move(image)) {}

    bool open() {
        static const char magic[] = "Sony PS2 Memory Card Format ";
        if (d_.size() < 0x154 || memcmp(d_.data(), magic, sizeof magic - 1)) return false;
        page_ = u16(&d_[0x28]);
        ppc_ = u16(&d_[0x2A]);
        alloc_ = u32(&d_[0x34]);
        root_ = u32(&d_[0x3C]);
        if (page_ != 512 || !ppc_ || ppc_ > 16) return false;
        // PCSX2 keeps each page's 16 spare (ECC) bytes: an 8 MB card is then 8.25 MB.
        const size_t pages = (size_t)u32(&d_[0x30]) * ppc_;
        raw_page_ = pages && d_.size() >= pages * (page_ + 16) ? page_ + 16 : page_;
        for (int i = 0; i < 32; i++) ifc_[i] = u32(&d_[0x50 + i * 4]);
        return true;
    }

    // Every file on the card the size of a game save, in a folder of its own name (SSX 3's layout).
    std::vector<Save> saves() {
        std::vector<Save> out;
        std::vector<uint8_t> root;
        if (!read_dir(root_, root)) return out;
        for (size_t i = 0; i + 512 <= root.size(); i += 512) {
            const uint8_t *e = &root[i];
            if ((u16(e) & 0x8020) != 0x8020) continue;   // a folder that exists
            std::string dir = entry_name(e);
            if (dir.empty() || dir == "." || dir == "..") continue;
            std::vector<uint8_t> files;
            if (!read_dir(u32(e + 0x10), files)) continue;
            for (size_t j = 0; j + 512 <= files.size(); j += 512) {
                const uint8_t *f = &files[j];
                if ((u16(f) & 0x8010) != 0x8010 || u32(f + 4) != kSaveSize || entry_name(f) != dir) continue;
                Save s;
                if (read_chain(u32(f + 0x10), kSaveSize, s.data) && !(s.name = profile_name(s.data)).empty())
                    out.push_back(std::move(s));
            }
        }
        return out;
    }

private:
    std::vector<uint8_t> d_;
    size_t page_ = 0, ppc_ = 0, raw_page_ = 0;
    uint32_t alloc_ = 0, root_ = 0, ifc_[32] = {};

    size_t cluster_size() const { return page_ * ppc_; }

    bool cluster(uint32_t n, uint8_t *out) const {               // n: absolute
        for (size_t p = 0; p < ppc_; p++) {
            size_t at = ((size_t)n * ppc_ + p) * raw_page_;
            if (at + page_ > d_.size()) return false;
            memcpy(out + p * page_, &d_[at], page_);
        }
        return true;
    }

    // The FAT entry of cluster n (relative to the allocatable area): two levels of tables through ifc_.
    bool fat(uint32_t n, uint32_t &entry) const {
        const size_t per = cluster_size() / 4;
        std::vector<uint8_t> c(cluster_size());
        size_t ifc = n / (per * per), fc = n / per % per;
        if (ifc >= 32 || !cluster(ifc_[ifc], c.data())) return false;
        if (!cluster(u32(&c[fc * 4]), c.data())) return false;
        entry = u32(&c[n % per * 4]);
        return true;
    }

    bool read_chain(uint32_t first, size_t len, std::vector<uint8_t> &out) const {
        std::vector<uint8_t> c(cluster_size());
        out.clear();
        uint32_t n = first;
        for (int guard = 0; out.size() < len && guard < 16384; guard++) {
            uint32_t e;
            if (!cluster(n + alloc_, c.data())) return false;
            out.insert(out.end(), c.begin(), c.end());
            if (out.size() >= len) break;
            if (!fat(n, e) || !(e & 0x80000000u) || (e & 0x7FFFFFFFu) == 0x7FFFFFFFu) return false;
            n = e & 0x7FFFFFFFu;
        }
        out.resize(len);
        return out.size() == len;
    }

    // A folder's entries (512 bytes each); its first entry, ".", holds how many there are.
    bool read_dir(uint32_t first, std::vector<uint8_t> &out) const {
        if (!read_chain(first, 512, out)) return false;
        uint32_t count = u32(&out[4]);
        return count && count < 4096 && read_chain(first, (size_t)count * 512, out);
    }

    static std::string entry_name(const uint8_t *e) {
        const char *n = (const char *)e + 0x40;
        return std::string(n, strnlen(n, 32));
    }
};

std::vector<uint8_t> read_file(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

bool write_file(const fs::path &p, const void *data, size_t n) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write((const char *)data, (std::streamsize)n);
    return (bool)f;
}

// The save's name as the game gives its own saves ("game " and the profile name in capitals), and the
// folder the game looks for it in: a hash of that name, 12 hex digits. The game opens a save it overwrites
// by that folder name, so a save in any other folder can be loaded but not saved over.
std::string save_name(const std::string &profile) {
    std::string n = "game ";
    for (char c : profile) n += (char)toupper((unsigned char)c);
    return n;
}
std::string save_folder(const std::string &name) {
    uint64_t h = 0;
    for (unsigned char c : name) h = (h * 65536 + c) % 0xFFFFFFFFFFC5ull;
    char folder[13];
    snprintf(folder, sizeof folder, "%012llX", (unsigned long long)h);
    return folder;
}

bool write_meta(const fs::path &dir, const std::string &name) {
    std::vector<uint8_t> b = {0xFF, 0xFE};
    for (char c : "Name=" + name + "\r\n") b.insert(b.end(), {(uint8_t)c, 0});
    return write_file(dir / "SaveMeta.xbx", b.data(), b.size());
}

// One save into UDATA/4541003c/<folder>: Data.ssx (the save and its signature), SaveMeta.xbx (its name in the
// game's list), SaveImage.xbx (the game's own picture). A save of that name already there stays as it is.
bool import(const Save &s, const fs::path &udata, const fs::path &game_dir) {
    uint8_t sig[20];
    ssx3_ps2save_sign(s.data.data(), s.data.size(), sig);
    const std::string name = save_name(s.name);
    const fs::path dir = udata / save_folder(name);
    std::error_code ec;
    if (fs::exists(dir, ec)) return true;
    fs::create_directories(dir, ec);
    std::vector<uint8_t> data = s.data;
    data.insert(data.end(), sig, sig + 20);
    bool ok = write_meta(dir, name) && write_file(dir / "Data.ssx", data.data(), data.size());
    fs::copy_file(game_dir / "data" / "icon" / "Game" / "SaveImage.xbx", dir / "SaveImage.xbx", ec);
    if (!ok) fs::remove_all(dir, ec);   // no half save in the game's list
    return ok;
}

// Saves imported before 1.5.1 sit in a folder named after their signature, under the name as typed: the game
// can load them but not save over them. Those (no save of the game's own is named that way) move to the
// folder the game looks in, under its name.
void fix_older_imports(const fs::path &udata) {
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (fs::directory_iterator it(udata, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec)) dirs.push_back(it->path());
    for (const fs::path &dir : dirs) {
        std::vector<uint8_t> d = read_file(dir / "Data.ssx");
        if (d.size() != kSaveSize + 20) continue;
        char sig_folder[13];
        for (int i = 0; i < 6; i++) snprintf(sig_folder + i * 2, 3, "%02X", d[kSaveSize + i]);
        if (dir.filename().u8string() != sig_folder) continue;
        d.resize(kSaveSize);
        const std::string profile = profile_name(d);
        if (profile.empty()) continue;
        const std::string name = save_name(profile);
        const fs::path to = udata / save_folder(name);
        if (fs::exists(to, ec) || !write_meta(dir, name)) continue;
        fs::rename(dir, to, ec);
        fprintf(stderr, "[PS2SAVE] \"%s\" moved to %s%s\n", profile.c_str(), to.filename().u8string().c_str(),
                ec ? " FAILED" : "");
    }
}

}  // namespace

extern "C" void ssx3_ps2save_import(const char *user_dir_utf8, const char *game_dir_utf8) {
    const fs::path user = fs::u8path(user_dir_utf8);
    const fs::path in = user / "ps2-saves", done = in / "imported";
    std::error_code ec;
    fs::create_directories(in, ec);   // so it is there to drop a save into
    fix_older_imports(user / "UDATA" / kTitleDir);
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(in, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it->path() == done) it.disable_recursion_pending();
        else if (it->is_regular_file(ec)) files.push_back(it->path());
    }
    for (const fs::path &p : files) {
        const uintmax_t size = fs::file_size(p, ec);
        std::vector<Save> saves;
        if (!ec && size == kSaveSize) {
            Save s{{}, read_file(p)};
            if (!(s.name = profile_name(s.data)).empty()) saves.push_back(std::move(s));
        } else if (!ec && size < 0x100000) {
            saves = psu_saves(read_file(p));
        } else if (!ec && size >= 0x800000 && size <= 0x2000000) {
            Card card(read_file(p));
            if (card.open()) saves = card.saves();
        }
        if (saves.empty()) continue;   // not an SSX 3 game save: left where it is
        bool all = true;
        for (const Save &s : saves) {
            const bool ok = import(s, user / "UDATA" / kTitleDir, fs::u8path(game_dir_utf8));
            fprintf(stderr, "[PS2SAVE] %s \"%s\" from %s\n", ok ? "imported" : "could not import", s.name.c_str(),
                    p.filename().u8string().c_str());
            all &= ok;
        }
        if (all) {
            fs::create_directories(done, ec);
            fs::rename(p, done / p.filename(), ec);
        }
    }
    fflush(stderr);
}
