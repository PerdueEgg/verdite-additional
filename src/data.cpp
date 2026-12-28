#include "data.h"
#include <cstring>
#include <algorithm>
#define STBI_SUPPORT_ZLIB
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb_image.h"

static bool seek64(FILE *f, uint64_t o) {
#ifdef _WIN32
    return _fseeki64(f, (long long)o, SEEK_SET) == 0;
#else
    return fseeko(f, (off_t)o, SEEK_SET) == 0;
#endif
}
#ifdef _WIN32
#include <windows.h>
FILE *open_utf8(const std::string &p, bool write) {
    wchar_t w[1024];
    MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, w, 1024);
    return _wfopen(w, write ? L"wb" : L"rb");
}
bool replace_utf8(const std::string &a, const std::string &b) {
    wchar_t x[1024], y[1024];
    MultiByteToWideChar(CP_UTF8, 0, a.c_str(), -1, x, 1024);
    MultiByteToWideChar(CP_UTF8, 0, b.c_str(), -1, y, 1024);
    return MoveFileExW(x, y, MOVEFILE_REPLACE_EXISTING) != 0;
}
bool remove_utf8(const std::string &a) {
    wchar_t x[1024];
    MultiByteToWideChar(CP_UTF8, 0, a.c_str(), -1, x, 1024);
    return DeleteFileW(x) != 0;
}
#else
FILE *open_utf8(const std::string &p, bool write) {
    return fopen(p.c_str(), write ? "wb" : "rb");
}
bool replace_utf8(const std::string &a, const std::string &b) {
    return rename(a.c_str(), b.c_str()) == 0;
}
bool remove_utf8(const std::string &a) {
    return remove(a.c_str()) == 0;
}
#endif
static void walk(Disc &d, uint32_t lba, uint32_t size, const std::string &path, int depth) {
    if (depth > 12 || size > 1 << 24)
        return;
    Bytes b(size);
    if (!seek64(d.f, (uint64_t)lba * 2048) || fread(b.data(), 1, size, d.f) != size)
        return;
    for (size_t i = 0; i < size;) {
        int n = b[i];
        if (!n) {
            i = (i / 2048 + 1) * 2048;
            continue;
        }
        if (i + n > size || n < 34)
            break;
        const uint8_t *r = &b[i];
        int ln = r[32];
        if (33 + ln > n)
            break;
        std::string nm((const char *)r + 33, ln);
        size_t s = nm.find(';');
        if (s != std::string::npos)
            nm.resize(s);
        if (!(ln == 1 && (unsigned char)r[33] < 2)) {
            std::string p = path + "/" + nm;
            if (r[25] & 2)
                walk(d, rd32(r + 2), rd32(r + 10), p, depth + 1);
            else
                d.files[p] = {rd32(r + 2), rd32(r + 10)};
        }
        i += n;
    }
}
bool Disc::open(const std::string &path) {
    if (f)
        fclose(f); // forget the disc opened before
    files.clear();
    f = open_utf8(path);
    if (!f)
        return false;
    uint8_t v[2048];
    if (!seek64(f, 16 * 2048) || fread(v, 1, 2048, f) != 2048 || memcmp(v + 1, "CD001", 5)) {
        fclose(f);
        f = nullptr;
        return false;
    }
    walk(*this, rd32(v + 158), rd32(v + 166), "", 0);
    return !files.empty();
}
bool Disc::read(const std::string &n, Bytes &o) {
    auto i = files.find(n);
    if (i == files.end())
        return false;
    o.resize(i->second.size);
    return seek64(f, (uint64_t)i->second.lba * 2048) && fread(o.data(), 1, o.size(), f) == o.size();
}
bool Disc::part(const std::string &n, uint64_t from, size_t len, Bytes &o) {
    auto i = files.find(n);
    if (i == files.end() || from + len > i->second.size)
        return false;
    o.resize(len);
    return seek64(f, (uint64_t)i->second.lba * 2048 + from) && fread(o.data(), 1, len, f) == len;
}
// ---- AES-128, decryption only
static uint8_t SB[256], IS[256];
static bool tabs = false;
static uint8_t mul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    while (b) {
        if (b & 1)
            r ^= a;
        a = (uint8_t)(a << 1 ^ (a & 0x80 ? 0x1b : 0));
        b >>= 1;
    }
    return r;
}
static uint8_t M9[256], MB[256], MD[256], ME[256];
static void init() {
    if (tabs)
        return;
    tabs = true;
    uint8_t p = 1, q = 1;
    do {
        p = (uint8_t)(p ^ (p << 1) ^ (p & 0x80 ? 0x1b : 0));
        q ^= q << 1;
        q ^= q << 2;
        q ^= q << 4;
        if (q & 0x80)
            q ^= 9;
        uint8_t x = (uint8_t)(q ^ (uint8_t)(q << 1 | q >> 7) ^ (uint8_t)(q << 2 | q >> 6) ^ (uint8_t)(q << 3 | q >> 5) ^
                              (uint8_t)(q << 4 | q >> 4));
        SB[p] = x ^ 0x63;
    } while (p != 1);
    SB[0] = 0x63;
    for (int i = 0; i < 256; i++)
        IS[SB[i]] = (uint8_t)i;
    for (int i = 0; i < 256; i++) {
        M9[i] = mul((uint8_t)i, 9);
        MB[i] = mul((uint8_t)i, 11);
        MD[i] = mul((uint8_t)i, 13);
        ME[i] = mul((uint8_t)i, 14);
    }
}
struct Aes {
    uint8_t k[176];
    Aes(const uint8_t *key) {
        init();
        memcpy(k, key, 16);
        uint8_t rc = 1;
        for (int i = 16; i < 176; i += 4) {
            uint8_t t[4];
            memcpy(t, k + i - 4, 4);
            if (i % 16 == 0) {
                uint8_t a = t[0];
                t[0] = SB[t[1]] ^ rc;
                t[1] = SB[t[2]];
                t[2] = SB[t[3]];
                t[3] = SB[a];
                rc = mul(rc, 2);
            }
            for (int j = 0; j < 4; j++)
                k[i + j] = k[i - 16 + j] ^ t[j];
        }
    }
    void dec(const uint8_t *in, uint8_t *out) const {
        uint8_t s[16], t[16];
        for (int i = 0; i < 16; i++)
            s[i] = in[i] ^ k[160 + i];
        for (int r = 9;; r--) {
            for (int c = 0; c < 4; c++)
                for (int w = 0; w < 4; w++)
                    t[((c + w) & 3) * 4 + w] = IS[s[c * 4 + w]];
            for (int i = 0; i < 16; i++)
                t[i] ^= k[r * 16 + i];
            if (!r)
                break;
            for (int c = 0; c < 4; c++) {
                uint8_t *a = t + c * 4;
                s[c * 4] = ME[a[0]] ^ MB[a[1]] ^ MD[a[2]] ^ M9[a[3]];
                s[c * 4 + 1] = M9[a[0]] ^ ME[a[1]] ^ MB[a[2]] ^ MD[a[3]];
                s[c * 4 + 2] = MD[a[0]] ^ M9[a[1]] ^ ME[a[2]] ^ MB[a[3]];
                s[c * 4 + 3] = MB[a[0]] ^ MD[a[1]] ^ M9[a[2]] ^ ME[a[3]];
            }
        }
        memcpy(out, t, 16);
    }
};
// CBC; a last piece shorter than a block borrows from the one before it (ciphertext stealing)
void decrypt(const Keys &k, const uint8_t *in, size_t n, uint8_t *out) {
    Aes a(k.key);
    uint8_t iv[16];
    memcpy(iv, k.iv, 16);
    size_t r = n % 16, m = r ? (n < 32 ? 0 : n - r - 16) : n;
    for (size_t i = 0; i < m; i += 16) {
        uint8_t c[16];
        memcpy(c, in + i, 16);
        a.dec(c, out + i);
        for (int j = 0; j < 16; j++)
            out[i + j] ^= iv[j];
        memcpy(iv, c, 16);
    }
    if (r && n > 16) {
        uint8_t c1[16], c2[16], x[16], y[16];
        memcpy(c1, in + m, 16);
        memcpy(c2, in + m + 16, r);
        a.dec(c1, x);
        for (size_t j = r; j < 16; j++)
            c2[j] = x[j];
        a.dec(c2, y);
        for (int j = 0; j < 16; j++)
            out[m + j] = y[j] ^ iv[j];
        for (size_t j = 0; j < r; j++)
            out[m + 16 + j] = x[j] ^ c2[j];
    }
}
// The key lies scrambled in the disc's own program; it is taken from there and never stored here.
bool find_keys(Disc &d, Keys &k) {
    Bytes b, g;
    if (!d.read("/PSP_GAME/SYSDIR/BOOT.BIN", b))
        return false;
    std::string any;
    for (auto &i : d.files)
        if (i.first.find("UmdGame02.adv") != std::string::npos || i.first.find("/main.dat") != std::string::npos)
            any = i.first;
    if (any.empty())
        return false;
    uint8_t head[48];
    if (!seek64(d.f, (uint64_t)d.files[any].lba * 2048) || fread(head, 1, 48, d.f) != 48)
        return false;
    // the table (128 bytes) lies a little before the key that opens it: 204 bytes in Adventure Player, 188 in King's
    // Field Additional
    for (int gap : {204, 188})
        for (size_t t = 0; t + gap + 24 <= b.size(); t += 4) {
            const uint8_t *mk = &b[t + gap];
            if (rd32(mk + 16) != 1 || rd32(mk + 20) != 0)
                continue;
            Aes a(mk);
            uint8_t p[128];
            for (int i = 0; i < 128; i += 16)
                a.dec(&b[t + i], p + i);
            for (int i = 0; i < 16; i++) {
                k.key[i] = p[i * 8 + 2];
                k.iv[i] = p[i * 8 + 4];
            }
            uint8_t o[32];
            decrypt(k, head + 16, 32, o);
            if (!memcmp(o, "ADVP", 4))
                return k.ok = true;
        }
    return false;
}
bool bnd_get(const Bytes &d, const char *name, Bytes &out) {
    if (d.size() < 32 || memcmp(d.data(), "BND", 3))
        return false;
    uint32_t n = rd32(&d[16]);
    for (uint32_t i = 0; i < n && 48 + 16 * i <= d.size(); i++) {
        const uint8_t *e = &d[32 + 16 * i];
        uint32_t o = rd32(e + 4), s = rd32(e + 8), nm = rd32(e + 12);
        if (nm && nm < d.size() && o + s <= d.size() && !strcmp((const char *)&d[nm], name)) {
            out.assign(d.begin() + o, d.begin() + o + s);
            return true;
        }
    }
    return false;
}
bool inflate_raw(const uint8_t *d, size_t n, size_t full, std::string &out) {
    out.resize(full);
    return stbi_zlib_decode_noheader_buffer(&out[0], (int)full, (const char *)d, (int)n) == (int)full;
}
bool jpg_decode(const uint8_t *d, size_t n, Image &o) {
    int c;
    o.id = o.number = 0;
    o.picture = true;
    uint8_t *p = stbi_load_from_memory(d, (int)n, &o.w, &o.h, &c, 4);
    if (!p) {
        o.w = 0;
        return false;
    }
    o.px.resize(o.w * o.h);
    memcpy(o.px.data(), p, o.px.size() * 4);
    stbi_image_free(p);
    return true;
}
static uint32_t color(int f, const uint8_t *p, int i) {
    if (f == 3)
        return rd32(p + 4 * i);
    uint32_t v = rd16(p + 2 * i);
    auto x = [](uint32_t c, int b) { return c * 255 / ((1u << b) - 1); };
    if (f == 0)
        return x(v & 31, 5) | x(v >> 5 & 63, 6) << 8 | x(v >> 11, 5) << 16 | 0xff000000u;
    if (f == 1)
        return x(v & 31, 5) | x(v >> 5 & 31, 5) << 8 | x(v >> 10 & 31, 5) << 16 | (v >> 15 ? 0xff000000u : 0);
    return x(v & 15, 4) | x(v >> 4 & 15, 4) << 8 | x(v >> 8 & 15, 4) << 16 | x(v >> 12, 4) << 24;
}
struct GimPart {
    const uint8_t *h = nullptr;
};
static void gim_walk(const uint8_t *d, size_t n, size_t p, size_t e, GimPart &im, GimPart &pal, int depth) {
    while (p + 16 <= e && p + 16 <= n) {
        int t = rd16(d + p);
        uint32_t s = rd32(d + p + 4), dt = rd32(d + p + 12);
        if (!s || depth > 4)
            break;
        if (t == 2 || t == 3)
            gim_walk(d, n, p + dt, p + s, im, pal, depth + 1);
        else if ((t == 4 || t == 5) && p + dt + 0x30 <= n)
            (t == 5 ? pal : im).h = d + p + dt;
        p += s;
    }
}
bool gim_decode(const uint8_t *d, size_t n, Image &o, Bytes *ind) {
    o.id = o.number = 0;
    o.picture = true;
    if (n < 32 || memcmp(d, "MIG.00", 6))
        return false;
    GimPart im, pal;
    gim_walk(d, n, 16, n, im, pal, 0);
    if (!im.h)
        return false;
    int f = rd16(im.h + 4), ord = rd16(im.h + 6), w = rd16(im.h + 8), h = rd16(im.h + 10), bpp = rd16(im.h + 12),
        pa = rd16(im.h + 14), ha = rd16(im.h + 16);
    if (f > 5 || !w || !h || (f > 3 && !pal.h))
        return false;
    if (!pa)
        pa = 16;
    if (!ha)
        ha = 8;
    int pitch = (w * bpp + 7) / 8;
    pitch = (pitch + pa - 1) / pa * pa;
    int H = (h + ha - 1) / ha * ha;
    const uint8_t *q = im.h + rd32(im.h + 0x1c);
    if (q + (size_t)pitch * H > d + n)
        return false;
    Bytes raw(q, q + (size_t)pitch * H);
    if (ord == 1) {
        size_t k = 0;
        for (int by = 0; by < H; by += 8)
            for (int bx = 0; bx < pitch; bx += 16)
                for (int y = 0; y < 8; y++) {
                    memcpy(&raw[(size_t)(by + y) * pitch + bx], q + k, 16);
                    k += 16;
                }
    }
    o.w = w;
    o.h = h;
    o.px.assign(w * h, 0);
    if (ind)
        ind->assign(w * h, 0);
    int pf = 0, pn = 0;
    const uint8_t *pp = nullptr;
    if (pal.h) {
        pf = rd16(pal.h + 4);
        pn = rd16(pal.h + 8);
        pp = pal.h + rd32(pal.h + 0x1c);
    }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t *r = &raw[(size_t)y * pitch];
            if (f < 4)
                o.px[y * w + x] = color(f, r, x);
            else {
                int i = f == 5 ? r[x] : r[x / 2] >> (4 * (x & 1)) & 15;
                if (ind)
                    (*ind)[y * w + x] = (uint8_t)i;
                if (i < pn)
                    o.px[y * w + x] = color(pf, pp, i);
            }
        }
    return true;
}
// ---- .adv
static std::string zs(const uint8_t *p, size_t mx) {
    std::string s;
    for (size_t i = 0; i < mx && p[i]; i++)
        if (p[i] != '\r')
            s += (char)p[i];
    return s;
}
struct View {
    const Bytes &b;
    uint32_t base;
    const uint8_t *at(uint32_t o, uint32_t n) const {
        return o >= base && o - base + (uint64_t)n <= b.size() ? &b[o - base] : nullptr;
    }
};
static bool events(const View &v, uint32_t o, std::vector<Event> &out) {
    const uint8_t *h = v.at(o, 8);
    if (!h)
        return false;
    uint32_t n = rd32(h);
    if (!n)
        return true;
    if (n > 9999)
        return false;
    const uint8_t *l = v.at(rd32(h + 4), 4 * n);
    if (!l)
        return false;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *e = v.at(rd32(l + 4 * i), 0x40);
        if (!e)
            return false;
        Event x;
        memcpy(x.mask, e, 50);
        x.flags = rd16(e + 0x32);
        x.item = rd16(e + 0x34);
        x.cmd = rd16(e + 0x36);
        x.s.n = (int)rd32(e + 0x38);
        if (x.s.n > 1) {
            x.s.code = v.at(rd32(e + 0x3c), (uint32_t)(x.s.n - 1) * 16 + 4);
        } else
            x.s.code = v.at(rd32(e + 0x3c), 4);
        if (!x.s.code)
            return false;
        out.push_back(x);
    }
    return true;
}
static bool texts(const View &v, uint32_t o, std::vector<std::string> &out) {
    const uint8_t *h = v.at(o, 8);
    if (!h)
        return false;
    uint32_t n = rd32(h);
    if (!n)
        return true;
    if (n > 9999)
        return false;
    const uint8_t *l = v.at(rd32(h + 4), 4 * n);
    if (!l)
        return false;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a = rd32(l + 4 * i);
        const uint8_t *s = v.at(a, 1);
        if (!s)
            return false;
        out.push_back(zs(s, v.b.size() - (a - v.base)));
    }
    return true;
}
static bool commands(const View &v, uint32_t o, uint32_t n, std::vector<Command> &out) {
    if (!n)
        return true;
    if (n > 4000)
        return false;
    const uint8_t *p = v.at(o, 32 * n);
    if (!p)
        return false;
    for (uint32_t i = 0; i < n; i++, p += 32)
        out.push_back({zs(p, 26), rd16(p + 26), rd16(p + 28) & 0xfff, rd16(p + 30)});
    return true;
}
bool Game::load(const Keys &k, const Bytes &file, std::string &err) {
    raw = file;
    err = "not an Adventure Player game";
    if (raw.size() < 0x1000)
        return false;
    uint8_t H[0x130];
    memcpy(H, &raw[0], 16);
    decrypt(k, &raw[16], 0x120, H + 16);
    if (memcmp(H + 16, "ADVP", 4))
        return false;
    title = zs(H + 0x90, 48);
    uint32_t tot = rd32(H + 0x58), hs = rd32(H + 0x5c);
    if (hs >= tot || tot > raw.size())
        return false;
    table.resize(tot - hs);
    decrypt(k, &raw[hs], table.size(), table.data());
    View t{table, hs};
    const uint8_t *w = t.at(hs, 0xa0);
    if (!w)
        return false;
    auto W = [&](int i) { return rd32(w + 4 * i); };
    start = (int)W(8);
    err = "damaged table";
    const uint8_t *it = t.at(W(2), W(1) * 32);
    if (!it)
        return false;
    for (uint32_t i = 0; i < W(1); i++, it += 32)
        items.push_back({zs(it, 24), (it[25] & 1) != 0, (it[25] & 2) != 0, (int16_t)rd16(it + 26)});
    if (!commands(t, W(4), W(3), cmds) || !::texts(t, W(5), texts) || !::events(t, W(6), events))
        return false;
    itemTab = zs(w + 0x34, 24);
    {
        int16_t v[9];
        for (int i = 0; i < 9; i++)
            v[i] = (int16_t)rd16(w + 0x60 + 2 * i);
        for (int i = 0; i < 9; i++) {
            sysSe[i] = v[i];
            sysVol[i] = w[0x74 + i];
        }
    }
    if (const uint8_t *p = t.at(W(9), 0xb0)) {
        tabGlobal = zs(p, 26);
        tabLocal = zs(p + 0x40, 26);
        uint32_t f = rd32(p + 0x60);
        if (const uint8_t *q = t.at(f, 16)) {
            uint32_t n = rd32(q), l = rd32(q + 4), n2 = rd32(q + 8), l2 = rd32(q + 12);
            const uint8_t *a = t.at(l, 16 * n), *b = n2 ? t.at(l2, 32 * n2) : nullptr;
            // entries: u16 1 = folder, u16 command or name, parent, next, first child
            if (a)
                for (uint32_t i = 0; i < n; i++, a += 16) {
                    Folder o;
                    o.type = rd16(a);
                    o.cmd = rd16(a + 2);
                    o.parent = (int)rd32(a + 4);
                    o.next = (int)rd32(a + 8);
                    o.first = (int)rd32(a + 12);
                    if (o.type == 1 && b && (uint32_t)o.cmd < n2)
                        o.name = zs(b + 32 * o.cmd, 28);
                    folders.push_back(o);
                }
        }
    }
    if (const uint8_t *p = t.at(rd32(w + 0x80), 16)) {
        uint32_t n = rd32(p), g = rd32(p + 4), im = rd32(p + 8), tl = rd32(p + 12);
        if (const uint8_t *q = t.at(g, 16 * n))
            for (uint32_t i = 0; i < n; i++, q += 16)
                groups.push_back({(int)rd32(q), (int16_t)rd16(q + 4), (int16_t)rd16(q + 6), rd16(q + 8), rd16(q + 10)});
        if (const uint8_t *q = t.at(im, 16)) {
            uint32_t s = rd32(q), o = rd32(q + 4), m = rd32(q + 8), l = rd32(q + 12);
            if (const uint8_t *z = t.at(o, s))
                gim_decode(z, s, sub);
            for (uint32_t i = 0; i < m; i++)
                if (const uint8_t *e = t.at(l + 16 * i, 16)) {
                    std::vector<Rect> r;
                    uint32_t c = rd32(e);
                    if (const uint8_t *z = t.at(rd32(e + 4), 8 * c))
                        for (uint32_t j = 0; j < c; j++, z += 8)
                            r.push_back({rd16(z), rd16(z + 2), rd16(z + 4), rd16(z + 6)});
                    rects.push_back(r);
                }
        }
        if (const uint8_t *q = t.at(tl, 16)) {
            uint32_t m = rd32(q), l = rd32(q + 4);
            for (uint32_t i = 0; i < m && i < 99; i++)
                if (const uint8_t *e = t.at(l + 16 * i, 16)) {
                    std::vector<int> r;
                    uint32_t c = rd32(e);
                    if (const uint8_t *z = t.at(rd32(e + 4), 2 * c))
                        for (uint32_t j = 0; j < c; j++)
                            r.push_back(rd16(z + 2 * j));
                    textLists.push_back(r);
                }
        }
    }
    if (const uint8_t *p = t.at(rd32(w + 0x84), 32))
        if (!memcmp(p, "BND", 3)) {
            uint32_t base = rd32(w + 0x84), n = rd32(p + 16);
            for (uint32_t i = 0; i < n; i++)
                if (const uint8_t *e = t.at(base + 32 + 16 * i, 16))
                    if (const uint8_t *q = t.at(base + rd32(e + 4), rd32(e + 8)))
                        se[(int)rd32(e)] = Bytes(q, q + rd32(e + 8));
        }
    uint32_t so = rd32(H + 0x70), sz = rd32(H + 0x74);
    if (so < raw.size() && so + (uint64_t)sz <= raw.size()) {
        skin.resize(sz);
        decrypt(k, &raw[so], sz, skin.data());
    }
    const uint8_t *bl = t.at(W(7), 8);
    if (!bl)
        return false;
    uint32_t bn = rd32(bl);
    const uint8_t *be = t.at(rd32(bl + 4), 16 * bn);
    if (!be || bn > 9999)
        return false;
    blocks.resize(bn);
    err = "damaged scene";
    for (uint32_t i = 0; i < bn; i++, be += 16) {
        uint32_t s = rd32(be), o = rd32(be + 8);
        if (o + (uint64_t)s > raw.size())
            return false;
        Bytes &b = blocks[i];
        b.resize(s);
        decrypt(k, &raw[o], s, b.data());
        View v{b, o};
        uint32_t n = rd32(&b[8]);
        const uint8_t *l = v.at(rd32(&b[12]), 4 * n);
        if (!l)
            return false;
        for (uint32_t j = 0; j < n; j++) {
            uint32_t a = rd32(l + 4 * j);
            const uint8_t *p = v.at(a, 0x60);
            if (!p)
                return false;
            Scene c;
            c.id = (int)rd32(p + 4);
            c.rows = rd16(p + 8);
            c.cols = rd16(p + 10);
            memcpy(c.invalid, p + 0x20, 50);
            c.full = p[0x52] & 1;
            c.direct = p[0x54] & 1;
            c.rect = p[0x56] & 1;
            c.selectable = p[0x57] & 1;
            if (!commands(v, rd32(p + 16), rd32(p + 12), c.cmds) || !::texts(v, rd32(p + 20), c.texts) ||
                !::events(v, rd32(p + 24), c.events))
                return false;
            const uint8_t *g = v.at(rd32(p + 28), 16);
            if (!g)
                return false;
            c.jpgSize = rd32(g);
            c.jpg = v.at(rd32(g + 4), c.jpgSize);
            if (!c.jpg)
                c.jpgSize = 0;
            if (c.id >= (int)scenes.size())
                scenes.resize(c.id + 1);
            scenes[c.id] = c;
        }
    }
    err.clear();
    return true;
}
uint64_t picture_number(const Image &m) {
    if (!m.number) {
        uint64_t h = 1469598103934665603ull;
        auto add = [&](uint32_t v) {
            for (int i = 0; i < 32; i += 8) {
                h ^= v >> i & 255;
                h *= 1099511628211ull;
            }
        };
        add(m.w);
        add(m.h);
        for (uint32_t c : m.px)
            add(c);
        m.number = h ? h : 1;
    }
    return m.number;
}
