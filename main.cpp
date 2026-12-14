/* Command-line driver. Run with --verify to compare against the reference. */
#include "foldlut_core.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using std::string;
using std::vector;

/* implemented in process.cpp */
extern bool img_read(const char* path, int& w, int& h, vector<unsigned char> planes[3]);
extern bool img_write(const char* path, int w, int h, const vector<unsigned char> planes[3]);

static inline int mirror(int p, int n) {
    return p < 0 ? -p : (p >= n ? 2 * (n - 1) - p : p);
}

/* Map a coordinate pair back to the original image. */
static inline void unrot(int q, int y, int x, int h, int w, int& oy, int& ox) {
    switch (q) {
        case 0: oy = y;         ox = x;         break;
        case 1: oy = x;         ox = w - 1 - y; break;
        case 2: oy = h - 1 - y; ox = w - 1 - x; break;
        default:oy = h - 1 - x; ox = y;         break;
    }
}

/* Process one color plane at a time. */
static void run_image(const vector<unsigned char> in_plane[3], int H, int W,
                      vector<unsigned char> out_plane[3]) {
    const int RH = H * SCALE, RW = W * SCALE;
    for (int ch = 0; ch < 3; ++ch) {
        vector<i32> acc((size_t)RH * RW, 0);

        for (int q = 0; q < 4; ++q) {
            int rh = (q & 1) ? W : H;
            int rw = (q & 1) ? H : W;
            for (int ry = 0; ry < rh; ++ry) {
                for (int rx = 0; rx < rw; ++rx) {
                    i32 win[CH], res[CH];
                    for (int r = 0; r < WIN; ++r) {
                        for (int c = 0; c < WIN; ++c) {
                            int ir = mirror(ry + r - WIN + 1, rh);
                            int ic = mirror(rx + c - WIN + 1, rw);
                            int iy, ix;
                            unrot(q, ir, ic, H, W, iy, ix);
                            win[r * WIN + c] = (i32)in_plane[ch][(size_t)iy * W + ix] - 128;
                        }
                    }
                    compute(win, res);
                    for (int o = 0; o < CH; ++o) {
                        int ty, tx;
                        unrot(q, ry * SCALE + o / SCALE, rx * SCALE + o % SCALE, RH, RW, ty, tx);
                        acc[(size_t)ty * RW + tx] += res[o];
                    }
                }
            }
        }

        out_plane[ch].resize((size_t)RH * RW);
        for (size_t i = 0; i < acc.size(); ++i)
            out_plane[ch][i] = (unsigned char)(clip(acc[i], -128, 127) + 128);
    }
}

int main(int argc, char** argv) {
    bool verify = false;
    for (int i = 1; i < argc; ++i)
        if (string(argv[i]) == "--verify") verify = true;

    if (!load_weights("weights.txt")) return 1;

    int W = 0, H = 0;
    vector<unsigned char> in_plane[3], out_plane[3];
    if (!img_read("baby_lr.png", W, H, in_plane)) {
        std::cerr << "cannot read baby_lr.png\n"; return 1;
    }

    run_image(in_plane, H, W, out_plane);

    int RH = H * SCALE, RW = W * SCALE;
    if (!img_write("baby_hr.png", RW, RH, out_plane)) {
        std::cerr << "cannot write baby_hr.png\n"; return 1;
    }
    std::cout << "wrote baby_hr.png (" << RW << "x" << RH << ")\n";

    if (verify) {
        int gw = 0, gh = 0;
        vector<unsigned char> gold[3];
        if (!img_read("baby_hr_golden.png", gw, gh, gold) || gw != RW || gh != RH) {
            std::cerr << "cannot read or size mismatch: baby_hr_golden.png\n"; return 1;
        }
        size_t bad = 0; int maxdiff = 0;
        for (int ch = 0; ch < 3; ++ch) {
            for (size_t i = 0; i < (size_t)RH * RW; ++i) {
                int d = (int)out_plane[ch][i] - (int)gold[ch][i];
                if (d != 0) ++bad;
                if (std::abs(d) > maxdiff) maxdiff = std::abs(d);
            }
        }
        std::cout << "pixels compared : " << (size_t)3 * RH * RW << "\n"
                  << "mismatches      : " << bad << "\n"
                  << "max abs diff    : " << maxdiff << "\n"
                  << (bad == 0 ? "BIT-EXACT PASS\n" : "FAIL\n");
        return bad == 0 ? 0 : 1;
    }
    return 0;
}
