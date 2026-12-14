/*
 * process.cpp -- self-contained image front/back end, no external libraries.
 *
 * Public interface (declared in main.cpp):
 *   bool img_read(const char* path, int& w, int& h,
 *                 std::vector<unsigned char> planes[3]);
 *   bool img_write(const char* path, int w, int h,
 *                  const std::vector<unsigned char> planes[3]);
 *
 * Reading supports non-interlaced 8-bit RGB (colour type 2) and RGBA (type 6)
 * PNGs, with all five row filters and stored/fixed/dynamic DEFLATE blocks.
 * Writing emits 8-bit RGB PNGs using stored (uncompressed) DEFLATE blocks.
 * Only the C++ standard library is used.
 */
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>
#include <algorithm>

namespace {

typedef unsigned char u8;
typedef uint32_t u32;

u32 rd32(const u8* p) {
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}
void wr32(std::vector<u8>& v, u32 x) {
    v.push_back((u8)(x >> 24)); v.push_back((u8)(x >> 16));
    v.push_back((u8)(x >> 8));  v.push_back((u8)x);
}

/* ---- CRC32 / Adler32 ---- */
u32 crc_table[256];
bool crc_ready = false;
void crc_init() {
    for (int n = 0; n < 256; ++n) {
        u32 c = (u32)n;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        crc_table[n] = c;
    }
    crc_ready = true;
}
u32 crc_upd(u32 crc, const u8* buf, size_t len) {
    if (!crc_ready) crc_init();
    for (size_t i = 0; i < len; ++i) crc = crc_table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}
u32 adler32(const std::vector<u8>& d) {
    u32 a = 1, b = 0;
    for (size_t i = 0; i < d.size(); ++i) {
        a = (a + d[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

/* ---- bit reader ---- */
struct BitReader {
    const u8* d; size_t n, pos; u32 buf; int cnt;
    BitReader(const u8* data, size_t len) : d(data), n(len), pos(0), buf(0), cnt(0) {}
    int bits(int need) {
        while (cnt < need) {
            if (pos >= n) return -1;
            buf |= (u32)d[pos++] << cnt;
            cnt += 8;
        }
        int v = (int)(buf & ((1u << need) - 1u));
        buf >>= need; cnt -= need;
        return v;
    }
    void align() { buf = 0; cnt = 0; }
};

/* ---- canonical Huffman (puff-style decode) ---- */
struct Huffman {
    int count[16];
    int symbol[288];
    void construct(const u8* len, int n) {
        for (int i = 0; i < 16; ++i) count[i] = 0;
        for (int i = 0; i < n; ++i) ++count[len[i]];
        count[0] = 0;
        int off[16]; off[0] = 0;
        for (int l = 1; l < 16; ++l) off[l] = off[l - 1] + count[l - 1];
        for (int i = 0; i < n; ++i) if (len[i]) symbol[off[len[i]]++] = i;
    }
    int decode(BitReader& br) const {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; ++l) {
            int b = br.bits(1);
            if (b < 0) return -1;
            code |= b;
            int cnt = count[l];
            if (code - cnt < first) return symbol[index + (code - first)];
            index += cnt;
            first = (first + cnt) << 1;
            code <<= 1;
        }
        return -1;
    }
};

const int LBASE[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
const int LEXT[29]  = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
const int DBASE[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
const int DEXT[30]  = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

/* raw DEFLATE -> bytes */
bool inflate(const u8* src, size_t srcLen, std::vector<u8>& out) {
    BitReader br(src, srcLen);
    int final;
    do {
        final = br.bits(1);
        if (final < 0) return false;
        int type = br.bits(2);
        if (type < 0) return false;

        if (type == 0) {                       /* stored */
            br.align();
            int len = br.bits(16), nlen = br.bits(16);
            if (len < 0 || nlen < 0 || ((len ^ 0xFFFF) != nlen)) return false;
            for (int i = 0; i < len; ++i) {
                int v = br.bits(8);
                if (v < 0) return false;
                out.push_back((u8)v);
            }
        } else if (type == 1 || type == 2) {   /* fixed / dynamic */
            Huffman lit, dist;
            if (type == 1) {
                u8 ll[288], dd[30];
                for (int i = 0; i < 288; ++i) ll[i] = (u8)((i < 144) ? 8 : (i < 256) ? 9 : (i < 280) ? 7 : 8);
                for (int i = 0; i < 30; ++i) dd[i] = 5;
                lit.construct(ll, 288);
                dist.construct(dd, 30);
            } else {
                int hlit = br.bits(5) + 257;
                int hdist = br.bits(5) + 1;
                int hclen = br.bits(4) + 4;
                if (br.bits(0) < 0) return false;
                if (hlit > 286 || hdist > 30 || hclen > 19) return false;
                static const int order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
                u8 cl[19] = {0};
                for (int i = 0; i < hclen; ++i) {
                    int v = br.bits(3);
                    if (v < 0) return false;
                    cl[order[i]] = (u8)v;
                }
                Huffman clh;
                clh.construct(cl, 19);
                std::vector<u8> lens;
                lens.reserve(hlit + hdist);
                while ((int)lens.size() < hlit + hdist) {
                    int s = clh.decode(br);
                    if (s < 0) return false;
                    if (s < 16) {
                        lens.push_back((u8)s);
                    } else if (s == 16) {
                        if (lens.empty()) return false;
                        int r = br.bits(2); if (r < 0) return false;
                        r += 3;
                        u8 prev = lens.back();
                        while (r-- && (int)lens.size() < hlit + hdist) lens.push_back(prev);
                    } else if (s == 17) {
                        int r = br.bits(3); if (r < 0) return false;
                        r += 3;
                        while (r-- && (int)lens.size() < hlit + hdist) lens.push_back(0);
                    } else if (s == 18) {
                        int r = br.bits(7); if (r < 0) return false;
                        r += 11;
                        while (r-- && (int)lens.size() < hlit + hdist) lens.push_back(0);
                    } else return false;
                }
                lit.construct(&lens[0], hlit);
                dist.construct(&lens[hlit], hdist);
            }

            for (;;) {
                int s = lit.decode(br);
                if (s < 0) return false;
                if (s < 256) {
                    out.push_back((u8)s);
                } else if (s == 256) {
                    break;
                } else {
                    int li = s - 257;
                    if (li < 0 || li >= 29) return false;
                    int ex = br.bits(LEXT[li]); if (ex < 0) return false;
                    int length = LBASE[li] + ex;
                    int ds = dist.decode(br);
                    if (ds < 0 || ds >= 30) return false;
                    int dex = br.bits(DEXT[ds]); if (dex < 0) return false;
                    int distance = DBASE[ds] + dex;
                    if (distance <= 0 || distance > (int)out.size()) return false;
                    for (int j = 0; j < length; ++j) out.push_back(out[out.size() - distance]);
                }
            }
        } else {
            return false;                      /* reserved */
        }
    } while (!final);
    return true;
}

void put_chunk(FILE* f, const char* type, const u8* data, size_t len) {
    u8 b[4];
    b[0] = (u8)(len >> 24); b[1] = (u8)(len >> 16); b[2] = (u8)(len >> 8); b[3] = (u8)len;
    fwrite(b, 1, 4, f);
    fwrite(type, 1, 4, f);
    if (len) fwrite(data, 1, len, f);
    u32 c = 0xFFFFFFFFu;
    c = crc_upd(c, (const u8*)type, 4);
    c = crc_upd(c, data, len);
    c ^= 0xFFFFFFFFu;
    b[0] = (u8)(c >> 24); b[1] = (u8)(c >> 16); b[2] = (u8)(c >> 8); b[3] = (u8)c;
    fwrite(b, 1, 4, f);
}

}  // namespace

/* --------------------------------------------------------------------------- */
/* public: read PNG -> three planes (interleaved RGB/RGBA flattened)           */
/* --------------------------------------------------------------------------- */
bool img_read(const char* path, int& w, int& h, std::vector<u8> planes[3]) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 8) { fclose(f); return false; }
    std::vector<u8> data((size_t)sz);
    if (fread(&data[0], 1, (size_t)sz, f) != (size_t)sz) { fclose(f); return false; }
    fclose(f);

    static const u8 sig[8] = {0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A};
    if (memcmp(&data[0], sig, 8) != 0) return false;

    int depth = 0, colour = -1, interlace = 1;
    std::vector<u8> idat;
    size_t p = 8;
    while (p + 12 <= data.size()) {
        u32 len = rd32(&data[p]);
        const u8* type = &data[p + 4];
        const u8* body = &data[p + 8];
        if ((size_t)p + 12 + len > data.size()) return false;
        if (memcmp(type, "IHDR", 4) == 0 && len >= 13) {
            w = (int)rd32(body);
            h = (int)rd32(body + 4);
            depth = body[8];
            colour = body[9];
            interlace = body[12];
        } else if (memcmp(type, "IDAT", 4) == 0) {
            idat.insert(idat.end(), body, body + len);
        } else if (memcmp(type, "IEND", 4) == 0) {
            break;
        }
        p += 12 + len;
    }
    int nch = (colour == 2) ? 3 : (colour == 6) ? 4 : 0;
    if (depth != 8 || nch == 0 || interlace != 0 || w <= 0 || h <= 0) return false;
    if (idat.size() < 6) return false;
    if ((idat[0] & 0x0F) != 8) return false;                 /* deflate */
    if ((((u32)idat[0] << 8) | idat[1]) % 31 != 0) return false;

    std::vector<u8> raw;
    if (!inflate(&idat[2], idat.size() - 6, raw)) return false;
    size_t stride = (size_t)w * nch;
    if (raw.size() < (size_t)h * (stride + 1)) return false;

    std::vector<u8> img((size_t)h * stride, 0);
    size_t rp = 0;
    for (int y = 0; y < h; ++y) {
        int ft = raw[rp++];
        u8* cur = &img[(size_t)y * stride];
        const u8* prev = y ? &img[(size_t)(y - 1) * stride] : NULL;
        for (size_t i = 0; i < stride; ++i) {
            int x = raw[rp++];
            int a = (i >= (size_t)nch) ? cur[i - nch] : 0;
            int b = prev ? prev[i] : 0;
            int c = (prev && i >= (size_t)nch) ? prev[i - nch] : 0;
            int v;
            switch (ft) {
                case 0: v = x; break;
                case 1: v = x + a; break;
                case 2: v = x + b; break;
                case 3: v = x + ((a + b) >> 1); break;
                case 4: {
                    int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c);
                    int pr = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
                    v = x + pr; break;
                }
                default: return false;
            }
            cur[i] = (u8)(v & 0xFF);
        }
    }
    for (int ch = 0; ch < 3; ++ch) planes[ch].assign((size_t)w * h, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            size_t si = ((size_t)y * w + x) * nch;
            size_t di = (size_t)y * w + x;
            planes[0][di] = img[si];
            planes[1][di] = img[si + 1];
            planes[2][di] = img[si + 2];
        }
    }
    return true;
}

/* --------------------------------------------------------------------------- */
/* public: three planes -> RGB PNG (stored DEFLATE, filter none)               */
/* --------------------------------------------------------------------------- */
bool img_write(const char* path, int w, int h, const std::vector<u8> planes[3]) {
    if (w <= 0 || h <= 0 || planes[0].size() != (size_t)w * h ||
        planes[1].size() != (size_t)w * h || planes[2].size() != (size_t)w * h) return false;

    std::vector<u8> raw;
    raw.reserve((size_t)h * (1 + (size_t)w * 3));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);                                    /* filter: none */
        for (int x = 0; x < w; ++x) {
            size_t i = (size_t)y * w + x;
            raw.push_back(planes[0][i]);
            raw.push_back(planes[1][i]);
            raw.push_back(planes[2][i]);
        }
    }

    std::vector<u8> z;
    z.push_back(0x78); z.push_back(0x01);                    /* zlib header */
    size_t pos = 0;
    do {
        size_t n = std::min((size_t)65535, raw.size() - pos);
        bool last = (pos + n == raw.size());
        z.push_back(last ? 1 : 0);                           /* BFINAL, BTYPE=00 */
        z.push_back((u8)(n & 0xFF)); z.push_back((u8)((n >> 8) & 0xFF));
        z.push_back((u8)(~n & 0xFF)); z.push_back((u8)((~n >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    } while (pos < raw.size());
    wr32(z, adler32(raw));

    FILE* f = fopen(path, "wb");
    if (!f) return false;
    static const u8 sig[8] = {0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A};
    fwrite(sig, 1, 8, f);
    u8 ihdr[13] = {0};
    ihdr[0] = (u8)(w >> 24); ihdr[1] = (u8)(w >> 16); ihdr[2] = (u8)(w >> 8); ihdr[3] = (u8)w;
    ihdr[4] = (u8)(h >> 24); ihdr[5] = (u8)(h >> 16); ihdr[6] = (u8)(h >> 8); ihdr[7] = (u8)h;
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    put_chunk(f, "IHDR", ihdr, 13);
    put_chunk(f, "IDAT", &z[0], z.size());
    put_chunk(f, "IEND", NULL, 0);
    fclose(f);
    return true;
}
