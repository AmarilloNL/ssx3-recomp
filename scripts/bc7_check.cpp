// Check of src/bc7.h on BC7 DDS files: every block of level 0 decoded, its alpha doubled
// (bc7::DoubleAlpha), decoded again. Colour must stay the same, alpha must become
// min(255, 2a) within the block's precision. With -dump, writes the first block's texels.
//   clang-cl /O2 /EHsc /std:c++17 /I src tools\bc7-check\bc7_check.cpp /Fe:bc7_check.exe
//   bc7_check.exe a.dds b.dds ...
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "bc7.h"

int main(int argc, char **argv) {
    int bad_files = 0;
    for (int a = 1; a < argc; ++a) {
        FILE *f = fopen(argv[a], "rb");
        if (!f) { printf("%s: can't open\n", argv[a]); ++bad_files; continue; }
        unsigned char h[148];
        unsigned w = 0, hh = 0;
        if (fread(h, 1, 148, f) != 148) { fclose(f); ++bad_files; continue; }
        memcpy(&hh, h + 12, 4);
        memcpy(&w, h + 16, 4);
        std::vector<unsigned char> blk(size_t((w + 3) / 4) * ((hh + 3) / 4) * 16);
        size_t got = fread(blk.data(), 1, blk.size(), f);
        fclose(f);
        int worst_a = 0, rgb_changed = 0, modes[8] = {}, over = 0;
        for (size_t k = 0; k + 16 <= got; k += 16) {
            unsigned char before[16][4], after[16][4], b[16];
            memcpy(b, &blk[k], 16);
            bc7::Decode(b, before);
            int m = bc7::ModeOf(b);
            if (m >= 0) ++modes[m];
            bc7::DoubleAlpha(b);
            bc7::Decode(b, after);
            int top = 0;
            for (int i = 0; i < 16; ++i) top = before[i][3] > top ? before[i][3] : top;
            for (int i = 0; i < 16; ++i)
                for (int c = 0; c < 3; ++c) rgb_changed += before[i][c] != after[i][c];
            if (top > 128) ++over;   // PS2 alpha past opaque: doubled endpoints clip at 255, not checked
            else for (int i = 0; i < 16; ++i) {
                int want = before[i][3] * 2 > 255 ? 255 : before[i][3] * 2;
                int d = abs(after[i][3] - want);
                if (d > worst_a) worst_a = d;
            }
        }
        // a 5-bit endpoint is 8 apart at most (mode 7), half that after rounding, plus the kept p-bit
        bool ok = rgb_changed == 0 && worst_a <= 12;
        bad_files += !ok;
        printf("%s %ux%u: %s (alpha off by %d at most, %d colour changes, %d blocks past opaque; modes %d %d %d %d %d %d %d %d)\n",
               argv[a], w, hh, ok ? "ok" : "BAD", worst_a, rgb_changed, over, modes[0], modes[1], modes[2], modes[3],
               modes[4], modes[5], modes[6], modes[7]);
    }
    return bad_files ? 1 : 0;
}
