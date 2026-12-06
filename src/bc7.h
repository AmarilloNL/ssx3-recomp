// bc7.h -- BC7 blocks: decoding (for small thumbnails) and doubling their alpha in place.
// The partition and anchor tables are the format's own (Direct3D 11 / Vulkan BC7).
#pragma once
#include <algorithm>
#include <cstdint>

namespace bc7 {

inline const uint16_t kP2[64] = {
    0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80, 0xE800, 0xFFE8,
    0xFF00, 0xFFF0, 0xF000, 0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE, 0x088C, 0x3110,
    0x6666, 0x366C, 0x17E8, 0x0FF0, 0x718E, 0x399C, 0xAAAA, 0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696,
    0xA55A, 0x73CE, 0x13C8, 0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660, 0x0272, 0x04E4, 0x4E40, 0x2720,
    0xC936, 0x936C, 0x39C6, 0x639C, 0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22};
inline const char *const kP3[64] = {
    "0011001102212222", "0001001122112221", "0000200122112211", "0222002200110111", "0000000011221122",
    "0011001100220022", "0022002211111111", "0011001122112211", "0000000011112222", "0000111111112222",
    "0000111122222222", "0012001200120012", "0112011201120112", "0122012201220122", "0011011211221222",
    "0011200122002220", "0001001101121122", "0111001120012200", "0000112211221122", "0022002200221111",
    "0111011102220222", "0001000122212221", "0000001101220122", "0000110022102210", "0122012200110000",
    "0012001211222222", "0110122112210110", "0000011012211221", "0022110211020022", "0110011020022222",
    "0011012201220011", "0000200022112221", "0000000211221222", "0222002200120011", "0011001200220222",
    "0120012001200120", "0000111122220000", "0120120120120120", "0120201212010120", "0011220011220011",
    "0011112222000011", "0101010122222222", "0000000021212121", "0022112200221122", "0022001100220011",
    "0220122102201221", "0101222222220101", "0000212121212121", "0101010101012222", "0222011102220111",
    "0002111200021112", "0000211221122112", "0222011101110222", "0002111211120002", "0110011001102222",
    "0000000021122112", "0110011022222222", "0022001100110022", "0022112211220022", "0000000000002112",
    "0002000100020001", "0222122202221222", "0101222222222222", "0111201122012220"};
inline const uint8_t kA2[64] = {15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
                                15, 2,  8,  2,  2,  8,  8,  15, 2,  8,  2,  2,  8,  8,  2,  2,
                                15, 15, 6,  8,  2,  8,  15, 15, 2,  8,  2,  2,  2,  15, 15, 6,
                                6,  2,  6,  8,  15, 15, 2,  2,  15, 15, 15, 15, 15, 2,  2,  15};
inline const uint8_t kA3a[64] = {3,  3,  15, 15, 8,  3,  15, 15, 8,  8,  6,  6,  6,  5,  3,  3,
                                 3,  3,  8,  15, 3,  3,  6,  10, 5,  8,  8,  6,  8,  5,  15, 15,
                                 8,  15, 3,  5,  6,  10, 8,  15, 15, 3,  15, 5,  15, 15, 15, 15,
                                 3,  15, 5,  5,  5,  8,  5,  10, 5,  10, 8,  13, 15, 12, 3,  3};
inline const uint8_t kA3b[64] = {15, 8,  8,  3,  15, 15, 3,  8,  15, 15, 15, 15, 15, 15, 15, 8,
                                 15, 8,  15, 3,  15, 8,  15, 8,  3,  15, 6,  10, 15, 15, 10, 8,
                                 15, 3,  15, 10, 10, 8,  9,  10, 6,  15, 8,  15, 3,  6,  6,  8,
                                 15, 3,  15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3,  15, 15, 8};
inline const uint8_t kW2[4] = {0, 21, 43, 64}, kW3[8] = {0, 9, 18, 27, 37, 46, 55, 64},
                     kW4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
struct Mode { uint8_t ns, pb, rb, isb, cb, ab, epb, spb, ib, ib2; };
inline const Mode kModes[8] = {{3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0},
                               {3, 6, 0, 0, 5, 0, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
                               {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2},
                               {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0}};

inline uint32_t Get(const uint8_t *b, int pos, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; ++i, ++pos) v |= uint32_t(b[pos >> 3] >> (pos & 7) & 1) << i;
    return v;
}
inline void Put(uint8_t *b, int pos, int n, uint32_t v) {
    for (int i = 0; i < n; ++i, ++pos) b[pos >> 3] = uint8_t((b[pos >> 3] & ~(1 << (pos & 7))) | (v >> i & 1) << (pos & 7));
}
inline int ModeOf(const uint8_t *b) {
    for (int m = 0; m < 8; ++m)
        if (b[0] >> m & 1) return m;
    return -1;
}
inline uint32_t Expand(uint32_t v, int n) { v <<= 8 - n; return v | v >> n; }

// One block -> 16 texels, RGBA bytes.
inline void Decode(const uint8_t *b, uint8_t out[16][4]) {
    const int m = ModeOf(b);
    if (m < 0) { std::fill(&out[0][0], &out[0][0] + 64, uint8_t(0)); return; }
    const Mode &M = kModes[m];
    int pos = m + 1;
    const uint32_t part = Get(b, pos, M.pb); pos += M.pb;
    const uint32_t rot = Get(b, pos, M.rb); pos += M.rb;
    const uint32_t sel = Get(b, pos, M.isb); pos += M.isb;
    const int ne = M.ns * 2;
    uint32_t ep[6][4];
    for (int c = 0; c < 3; ++c)
        for (int e = 0; e < ne; ++e, pos += M.cb) ep[e][c] = Get(b, pos, M.cb);
    for (int e = 0; e < ne; ++e) {
        ep[e][3] = M.ab ? Get(b, pos, M.ab) : 255;
        if (M.ab) pos += M.ab;
    }
    uint32_t pbit[6] = {};
    const bool hasp = M.epb || M.spb;
    if (M.epb) for (int e = 0; e < ne; ++e) pbit[e] = Get(b, pos++, 1);
    if (M.spb) for (int s = 0; s < M.ns; ++s) pbit[2 * s] = pbit[2 * s + 1] = Get(b, pos++, 1);
    for (int e = 0; e < ne; ++e)
        for (int c = 0; c < (M.ab ? 4 : 3); ++c) {
            int n = c < 3 ? M.cb : M.ab;
            uint32_t v = ep[e][c];
            if (hasp) { v = v << 1 | pbit[e]; ++n; }
            ep[e][c] = Expand(v, n);
        }
    auto subset = [&](int i) -> int {
        return M.ns == 1 ? 0 : M.ns == 2 ? kP2[part] >> i & 1 : kP3[part][i] - '0';
    };
    auto anchor = [&](int i) {
        return i == 0 || (M.ns == 2 && i == kA2[part]) || (M.ns == 3 && (i == kA3a[part] || i == kA3b[part]));
    };
    auto weight = [](int bits, uint32_t i) { return bits == 2 ? kW2[i] : bits == 3 ? kW3[i] : kW4[i]; };
    uint32_t idx[16], idx2[16] = {};
    for (int i = 0; i < 16; ++i) {
        const int n = anchor(i) ? M.ib - 1 : M.ib;
        idx[i] = Get(b, pos, n); pos += n;
    }
    if (M.ib2)
        for (int i = 0; i < 16; ++i) {
            const int n = i == 0 ? M.ib2 - 1 : M.ib2;
            idx2[i] = Get(b, pos, n); pos += n;
        }
    for (int i = 0; i < 16; ++i) {
        const int s = subset(i);
        const uint32_t *e0 = ep[2 * s], *e1 = ep[2 * s + 1];
        uint32_t wc, wa;
        if (!M.ib2) wc = wa = weight(M.ib, idx[i]);
        else if (sel) { wc = weight(M.ib2, idx2[i]); wa = weight(M.ib, idx[i]); }
        else { wc = weight(M.ib, idx[i]); wa = weight(M.ib2, idx2[i]); }
        uint32_t px[4];
        for (int c = 0; c < 4; ++c) {
            const uint32_t w = c < 3 ? wc : wa;
            px[c] = ((64 - w) * e0[c] + w * e1[c] + 32) >> 6;
        }
        if (rot) std::swap(px[3], px[rot - 1]);
        for (int c = 0; c < 4; ++c) out[i][c] = uint8_t(px[c]);
    }
}

// An endpoint field (n bits, optional p-bit kept as it is) rewritten to twice its value, at most 255.
inline void TwiceAt(uint8_t *b, int pos, int n, int pbit) {
    const int nn = n + (pbit >= 0);
    uint32_t v = Get(b, pos, n);
    const uint32_t full = pbit >= 0 ? (v << 1 | uint32_t(pbit)) : v;
    const uint32_t t = std::min(255u, 2 * Expand(full, nn));
    const int q = int((t * ((1u << nn) - 1) + 127) / 255);
    int nv = pbit >= 0 ? (q - pbit + 1) >> 1 : q;
    nv = std::clamp(nv, 0, (1 << n) - 1);
    Put(b, pos, n, uint32_t(nv));
}

// Alpha x2 (PS2 textures: 128 is opaque). Modes 0-3 carry no alpha (255 already).
inline void DoubleAlpha(uint8_t *b) {
    switch (ModeOf(b)) {
    case 4: {
        const uint32_t rot = Get(b, 5, 2);   // rotated: the alpha is stored in that colour's field
        if (rot) for (int e = 0; e < 2; ++e) TwiceAt(b, 8 + int(rot - 1) * 10 + e * 5, 5, -1);
        else for (int e = 0; e < 2; ++e) TwiceAt(b, 38 + e * 6, 6, -1);
        break;
    }
    case 5: {
        const uint32_t rot = Get(b, 6, 2);
        if (rot) for (int e = 0; e < 2; ++e) TwiceAt(b, 8 + int(rot - 1) * 14 + e * 7, 7, -1);
        else for (int e = 0; e < 2; ++e) TwiceAt(b, 50 + e * 8, 8, -1);
        break;
    }
    case 6:
        for (int e = 0; e < 2; ++e) TwiceAt(b, 49 + e * 7, 7, int(Get(b, 63 + e, 1)));
        break;
    case 7:
        for (int e = 0; e < 4; ++e) TwiceAt(b, 74 + e * 5, 5, int(Get(b, 94 + e, 1)));
        break;
    default:
        break;
    }
}

// Alpha 255 everywhere (the fields DoubleAlpha rewrites, at their largest; modes 6 and 7 share
// the p-bit with the colour, which moves its lowest bit at most). Modes 0-3 carry no alpha.
inline void OpaqueAlpha(uint8_t *b) {
    auto full = [b](int pos, int n, int pbit_pos) {
        Put(b, pos, n, (1u << n) - 1);
        if (pbit_pos >= 0) Put(b, pbit_pos, 1, 1);
    };
    switch (ModeOf(b)) {
    case 4: {
        const uint32_t rot = Get(b, 5, 2);
        for (int e = 0; e < 2; ++e) rot ? full(8 + int(rot - 1) * 10 + e * 5, 5, -1) : full(38 + e * 6, 6, -1);
        break;
    }
    case 5: {
        const uint32_t rot = Get(b, 6, 2);
        for (int e = 0; e < 2; ++e) rot ? full(8 + int(rot - 1) * 14 + e * 7, 7, -1) : full(50 + e * 8, 8, -1);
        break;
    }
    case 6:
        for (int e = 0; e < 2; ++e) full(49 + e * 7, 7, 63 + e);
        break;
    case 7:
        for (int e = 0; e < 4; ++e) full(74 + e * 5, 5, 94 + e);
        break;
    default:
        break;
    }
}

}  // namespace bc7
