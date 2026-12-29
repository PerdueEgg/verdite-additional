#include "font.h"
#include <cmath>
#include <cstring>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"
static const uint16_t SJIS[] = {
#include "sjis.inc"
};
// how the font sits in the games' 16 x 16 places, and how much the strokes of Japanese text are strengthened
// (parts of the height). Western text stays as the font has it: strengthening spoils its curves.
static const float BASE = .86f, THICK = .026f, FLAT = .014f, BOLD = .05f;
static int unicode(int c) {
    if (c < 0x80)
        return c;
    if (c < 0x100)
        return c >= 0xa1 && c <= 0xdf ? c - 0xa1 + 0xff61 : 0;
    int a = c >> 8, b = c & 255;
    a = a >= 0x81 && a <= 0x9f ? a - 0x81 : a >= 0xe0 && a <= 0xfc ? a - 0xe0 + 31 : -1;
    return a < 0 || b < 0x40 || b > 0xfc ? 0 : SJIS[a * 189 + b - 0x40];
}
TypeFace::File::File() : info(new stbtt_fontinfo) {}
TypeFace::File::~File() {
    delete info;
}
bool TypeFace::File::load(const std::string &path) {
    ready = false;
    known.clear();
    data.clear();
    FILE *f = open_utf8(path);
    if (!f)
        return false;
    uint8_t b[65536];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)))
        data.insert(data.end(), b, b + n);
    fclose(f);
    int at = data.size() > 1000 ? stbtt_GetFontOffsetForIndex(data.data(), 0) : -1;
    return ready = at >= 0 && stbtt_InitFont(info, data.data(), at) != 0;
}
int TypeFace::File::glyph(int code) {
    auto i = known.find(code);
    if (i != known.end())
        return i->second;
    int u = !ready ? 0 : code == OPEN ? 0x201c : code == '"' ? 0x201d : code == '\'' ? 0x2019 : unicode(code);
    if (ready && (u == 0x201d || u == 0x2019) && code < 128 && stbtt_FindGlyphIndex(info, code)) {
        int adv, lsb;
        stbtt_GetGlyphHMetrics(info, stbtt_FindGlyphIndex(info, u), &adv, &lsb);
        if (adv * stbtt_ScaleForMappingEmToPixels(info, 1) > .8f) // as wide as a Japanese letter
            u = code;
    }
    return known[code] = u ? stbtt_FindGlyphIndex(info, u) : 0;
}
bool TypeFace::japanese(const std::string &s) {
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = s[i];
        if ((c >= 0x81 && c <= 0x9f) || c >= 0xe0) {
            if ((c << 8 | (unsigned char)(i + 1 < s.size() ? s[i + 1] : 0)) >= 0x829f)
                return true;
            i++;
        } else if (c >= 0xa0)
            return true;
    }
    return false;
}
bool TypeFace::western(const std::string &s) {
    bool any = false;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = s[i];
        if ((c >= 0x81 && c <= 0x9f) || c >= 0xe0) {
            if ((c << 8 | (unsigned char)(i + 1 < s.size() ? s[i + 1] : 0)) >= 0x829f)
                return false;
            i++;
        } else if (c >= 0xa0)
            return false;
        else if (c == '#' && i + 2 < s.size() && s[i + 1] != '#') { // a mark, not text
            i++;
            if (s[i + 1] == '[')
                while (i + 1 < s.size() && s[i] != ']')
                    i++;
        } else
            any = any || isalpha(c);
    }
    return any;
}
// widens the shapes in one direction: every point takes the largest of itself and the n before it
static void widen(std::vector<uint8_t> &p, int W, int H, int n, bool down) {
    std::vector<uint8_t> o = p;
    int step = down ? W : 1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t &q = o[(size_t)y * W + x];
            for (int k = 1; k <= n && (down ? y : x) >= k && q < 255; k++)
                q = std::max(q, p[(size_t)y * W + x - (size_t)k * step]);
        }
    p.swap(o);
}
static const float EDGE = .05f; // space beside a quotation mark; the font has much more
static const float AIR = .024f; // added between letters, which stand closer when narrowed
static int parts(int S) {       // letters are drawn so many times larger first
    return S <= 80 ? 8 : S <= 160 ? 4 : 2;
}
// Looks for the upright strokes of a letter at the middle of the small letters' height. In parts: left edges of the
// first and the last one (-1 = none), width of the first, and the edges of the whole letter.
void TypeFace::upright(int g, float sx, float sy, int S, int &first, int &last, int &stroke, int &left, int &right) {
    const int K = parts(S);
    int bx, by, ex, ey, a, b, c, d;
    first = last = -1;
    stroke = 0;
    stbtt_GetGlyphBitmapBox(latin.info, g, sx * K, sy * K, &bx, &by, &ex, &ey);
    left = bx;
    right = ex;
    if (ex <= bx || ey <= by || !stbtt_GetGlyphBox(latin.info, latin.glyph('x'), &a, &b, &c, &d))
        return;
    int W = ex - bx, H = ey - by;
    std::vector<uint8_t> p((size_t)W * H);
    stbtt_MakeGlyphBitmap(latin.info, p.data(), ex - bx, H, W, sx * K, sy * K, g);
    int y0 = std::max(0, (int)(-.65f * d * sy * K) - by), y1 = std::min(H, (int)(-.35f * d * sy * K) - by);
    if (y1 <= y0)
        return;
    const int most = std::max(2, (int)(.2f * S * K));
    for (int x = 0, from = -1; x <= W; x++) {
        int n = 0;
        for (int y = y0; x < W && y < y1; y++)
            n += p[(size_t)y * W + x] > 127;
        bool in = x < W && n * 10 >= (y1 - y0) * 8;
        if (in && from < 0)
            from = x;
        if (!in && from >= 0) {
            if (x - from < most && x - from >= K / 2) {
                if (first < 0) {
                    first = from + bx;
                    stroke = x - from;
                }
                last = from + bx;
            }
            from = -1;
        }
    }
}
const TypeFace::Fit &TypeFace::fit(int code, int S) {
    auto it = fits.find(code << 10 | S);
    if (it != fits.end())
        return it->second;
    Fit &o = fits[code << 10 | S];
    const int K = parts(S), g = latin.glyph(code);
    const float em = stbtt_ScaleForMappingEmToPixels(latin.info, (float)S);
    auto whole = [](float v) { return (int)floorf(v + .5f); };
    // All letters get the same height factor, one that brings the small ones to whole points. Round letters reach a
    // little over the lines, as the font has it: moving them would lift the straight strokes of a u or d off the line.
    int x0, y0, x1, small = 1;
    stbtt_GetGlyphBox(latin.info, latin.glyph('x'), &x0, &y0, &x1, &small);
    o.sy = (float)std::max(1, whole(small * em)) / small;
    int first, last, stroke, left, right;
    o.sx = em * narrow;
    int adv, lsb;
    stbtt_GetGlyphHMetrics(latin.info, g, &adv, &lsb);
    float width = adv * o.sx * K + AIR * S * K; // in parts, with a little air
    upright(g, o.sx, o.sy, S, first, last, stroke, left, right);
    if (code == '"' || code == '\'' || code == OPEN) {
        o.x = whole(EDGE * S) * K - left;
        o.advance = whole((right - left) / (float)K + 2 * EDGE * S);
    } else if (first < 0 || !isalpha(code)) {
        const int start = whole((left + AIR / 2 * S * K) / K); // the same with the edges of the letter
        o.x = start * K - left;
        o.advance =
            std::max(1, right > left ? start + (right - left + K - 1) / K + whole((width - AIR / 2 * S * K - right) / K)
                                     : whole(width / K));
    } else {
        const float before = first + AIR / 2 * S * K, after = width - AIR / 2 * S * K - last;
        if (last > first) { // the distance between the strokes too
            o.sx *= (float)std::max(1, whole((last - first) / (float)K)) * K / (last - first);
            upright(g, o.sx, o.sy, S, first, last, stroke, left, right);
        }
        const int start = whole(before / K);
        o.x = start * K - first;
        o.advance = std::max(1, start + whole((last - first) / (float)K) + whole(after / K));
    }
    // the feet of two letters never meet
    if (right > left && isalpha(code)) {
        while (left + o.x < K / 2 + 1) {
            o.x += K;
            o.advance++;
        }
        while (o.advance * K - (right + o.x) < K / 2 + 1)
            o.advance++;
    }
    return o;
}
float TypeFace::advance(int code, int next, float zoom) {
    const int S = std::max(6, std::min(400, (int)(16 * zoom + .5f)));
    int n = fit(code, S).advance;
    if (next && code != OPEN && natural(next))
        n += (int)floorf(stbtt_GetGlyphKernAdvance(latin.info, latin.glyph(code), latin.glyph(next)) * narrow *
                             stbtt_ScaleForMappingEmToPixels(latin.info, (float)S) +
                         .5f);
    return n / zoom;
}
const TypeFace::Letter *TypeFace::letter(int code, Style style, bool bold, float size, float X, float Y, float &px,
                                         float &py) {
    const bool nat = style == NATURAL;
    File &f = nat ? latin : main;
    int g = f.glyph(code);
    if (!g)
        return nullptr;
    // letters may start at any quarter of a point, so that the gaps between them stay even
    const int S = std::max(6, std::min(400, (int)(size + .5f))),
              quarter = nat ? (int)floorf(X + .5f) * 4 : (int)floorf(X * 4 + .5f);
    const int part = quarter & 3;
    px = (float)(quarter >> 2);
    py = floorf(Y + .5f);
    uint64_t key = (uint64_t)code << 16 | S << 5 | part << 3 | (int)bold << 2 | (int)style;
    auto it = made.find(key);
    if (it == made.end()) {
        if (made.size() > 4000)
            made.clear();
        Letter &o = made[key];
        // Drawn some times larger, strengthened there and then brought down: all strokes get the same weight.
        const int K = parts(S);
        float em = stbtt_ScaleForMappingEmToPixels(f.info, (float)S), sx = em, sy = em, x0, y0 = BASE * S;
        int tx = (int)(((style == JAPANESE ? THICK : 0) + (bold ? BOLD : 0)) * S * K + .5f),
            ty = (int)((style == JAPANESE ? FLAT : 0) * S * K + .5f);
        int adv, lsb;
        stbtt_GetGlyphHMetrics(f.info, g, &adv, &lsb);
        if (nat) {
            const Fit &t = fit(code, S);
            sx = t.sx;
            sy = t.sy;
            tx = (bold ? (int)(BOLD * S * K + .5f) : 0);
            x0 = (float)t.x / K;
            y0 = floorf(y0 + .5f);
        } else if (code == OPEN) // stands at the right side of a wide place in the font
            x0 = .1f * S - lsb * em;
        else
            x0 = ((code > 255 ? S : S / 2.f) - adv * em - (style == JAPANESE ? THICK * S : 0)) / 2;
        int bx, by, ex, ey;
        stbtt_GetGlyphBitmapBox(f.info, g, sx * K, sy * K, &bx, &by, &ex, &ey);
        if (ex > bx && ey > by) {
            int hx = (int)floorf((x0 + part / 4.f) * K + .5f) + bx,
                hy = (int)floorf(y0 * K + .5f) + by - (nat ? ty : ty / 2);
            int ix = (int)floorf((float)hx / K), iy = (int)floorf((float)hy / K);
            int W = (hx + ex - bx + tx + K) / K - ix + 1, H = (hy + ey - by + ty + K) / K - iy + 1;
            std::vector<uint8_t> big((size_t)W * K * H * K), sum((size_t)W * H);
            stbtt_MakeGlyphBitmap(f.info, &big[(size_t)(hy - iy * K) * W * K + hx - ix * K], ex - bx, ey - by, W * K,
                                  sx * K, sy * K, g);
            widen(big, W * K, H * K, tx, false);
            widen(big, W * K, H * K, ty, true);
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) {
                    int t = 0;
                    for (int j = 0; j < K; j++)
                        for (int i = 0; i < K; i++)
                            t += big[(size_t)(y * K + j) * W * K + x * K + i];
                    sum[(size_t)y * W + x] = (uint8_t)(t / (K * K));
                }
            int off = std::max(1, (int)(S / 16.f + .5f));
            auto a = std::make_shared<Image>(), b = std::make_shared<Image>();
            a->w = b->w = W + off;
            a->h = b->h = H + off;
            a->px.assign((size_t)a->w * a->h, 0xffffff);
            b->px = a->px;
            for (int y = 0; y < a->h; y++)
                for (int x = 0; x < a->w; x++) {
                    int c = x < W && y < H ? sum[y * W + x] : 0,
                        d = x >= off && y >= off ? sum[(y - off) * W + x - off] * (255 - c) / 255 : 0;
                    a->px[y * a->w + x] |= (uint32_t)c << 24;
                    b->px[y * a->w + x] |= (uint32_t)d << 24;
                }
            o.body = a;
            o.shade = b;
            o.x = ix;
            o.y = iy;
        }
        it = made.find(key);
    }
    px += it->second.x;
    py += it->second.y;
    return &it->second;
}
