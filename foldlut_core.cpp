/* Integer inference and weight loading. */
#include "foldlut_core.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>

using std::string;
using std::vector;

/* Data and index bounds loaded from weights.txt. */
static vector<vector<i32> > tbl[6];
static vector<i32> st_lo[2][3], st_hi[2][3], st_off[2][3];

bool load_weights(const string& path) {
    std::ifstream in(path.c_str());
    if (!in) { std::cerr << "cannot open " << path << "\n"; return false; }

    int cur = -1, row = 0, rows = 0, cols = 0;
    string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        string tok;
        if (!(ss >> tok)) continue;

        if (tok == "TABLE") {
            ss >> cur >> rows >> cols;
            if (cur < 0 || cur >= 6) return false;
            tbl[cur].assign(rows, vector<i32>(cols, 0));
            row = 0;
        } else if (cur >= 0 && row < rows) {
            std::istringstream rs(line);
            for (int c = 0; c < cols; ++c) rs >> tbl[cur][row][c];
            ++row;
        } else if (tok[0] == 'r' || tok[0] == 'v') {
            int n = 0;
            if (!(ss >> n) || n != CH) continue;
            vector<i32> v(n);
            for (int i = 0; i < n; ++i) ss >> v[i];

            if      (tok == "r0l")  st_lo[0][0]  = v;
            else if (tok == "r0o")  st_off[0][0] = v;
            else if (tok == "r1l")  st_lo[1][0]  = v;
            else if (tok == "r1o")  st_off[1][0] = v;
            else if (tok == "v00l") st_lo[0][1]  = v;
            else if (tok == "v00h") st_hi[0][1]  = v;
            else if (tok == "v00o") st_off[0][1] = v;
            else if (tok == "v01l") st_lo[0][2]  = v;
            else if (tok == "v01h") st_hi[0][2]  = v;
            else if (tok == "v01o") st_off[0][2] = v;
            else if (tok == "v10l") st_lo[1][1]  = v;
            else if (tok == "v10h") st_hi[1][1]  = v;
            else if (tok == "v10o") st_off[1][1] = v;
            else if (tok == "v11l") st_lo[1][2]  = v;
            else if (tok == "v11h") st_hi[1][2]  = v;
            else if (tok == "v11o") st_off[1][2] = v;
        }
    }
    /* These upper bounds are implicit in the file format. */
    st_hi[0][0].assign(CH, 31);
    st_hi[1][0].assign(CH, 3);
    for (int t = 0; t < 6; ++t) if (tbl[t].empty()) return false;
    return true;
}

/* Accumulate the selected rows before rounding down and clipping. */
static void sum_rows(int tid, const i32 in[CH],
                      const vector<i32>& lo, const vector<i32>& hi, const vector<i32>& off,
                      i32 out[CH], i32 cmin, i32 cmax) {
    i32 acc[CH] = {0};
    for (int c = 0; c < CH; ++c) {
        i32 idx = clip(in[c], lo[c], hi[c]) - lo[c] + off[c];
        const vector<i32>& row = tbl[tid][idx];
        for (int o = 0; o < CH; ++o) acc[o] += row[o];
    }
    for (int o = 0; o < CH; ++o) out[o] = clip(shr4(acc[o]), cmin, cmax);
}

void compute(const i32 win[CH], i32 out[CH]) {
    i32 partial[2][CH];
    for (int b = 0; b < 2; ++b) {
        i32 cur[CH], nxt[CH];
        for (int i = 0; i < CH; ++i)
            cur[i] = (b == 0) ? (win[i] >> 2) : (win[i] & 3);

        for (int s = 0; s < 3; ++s) {
            i32 cmin = (s < 2) ? (b == 0 ? -32 : 0) : -128;
            i32 cmax = (s < 2) ? (b == 0 ?  31 : 3) :  127;
            sum_rows(2 * s + b, cur, st_lo[b][s], st_hi[b][s], st_off[b][s], nxt, cmin, cmax);
            std::copy(nxt, nxt + CH, cur);
        }
        std::copy(cur, cur + CH, partial[b]);
    }
    for (int o = 0; o < CH; ++o)
        out[o] = clip(partial[0][o] + partial[1][o], -128, 127);
}
