#include "font.h"
#include <cmath>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"
static const uint16_t SJIS[] = {
#include "sjis.inc"
};
// how the font sits in the games' 16 x 16 places, and how much its thin lines are strengthened (parts of the height)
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
TypeFace::TypeFace() : info(new stbtt_fontinfo) {}
TypeFace::~TypeFace() {
    delete info;
}
bool TypeFace::load(const std::string &path) {
    ready = false;
    made.clear();
    inks.clear();
    known.clear();
    FILE *f = open_utf8(path);
    if (!f)
        return false;
    file.clear();
    uint8_t b[65536];
    size_t n;
    while ((n = fread(b, 1, sizeof b, f)))
        file.insert(file.end(), b, b + n);
    fclose(f);
    int at = file.size() > 1000 ? stbtt_GetFontOffsetForIndex(file.data(), 0) : -1;
    return ready = at >= 0 && stbtt_InitFont(info, file.data(), at) != 0;
}
int TypeFace::glyph(int code) {
    auto i = known.find(code);
    if (i != known.end())
        return i->second;
    int u = !ready ? 0 : code == OPEN ? 0x201c : unicode(code);
    return known[code] = u ? stbtt_FindGlyphIndex(info, u) : 0;
}
bool TypeFace::has(int code) {
    return glyph(code) != 0;
}
float TypeFace::start(int code) {
    int adv, lsb;
    float s = stbtt_ScaleForMappingEmToPixels(info, 1);
    stbtt_GetGlyphHMetrics(info, glyph(code), &adv, &lsb);
    if (code == OPEN) // stands at the right side of a wide place in the font
        return .1f - lsb * s;
    return ((code > 255 ? 1 : .5f) - adv * s - THICK) / 2;
}
void TypeFace::ink(int code, float &l, float &r) {
    auto i = inks.find(code);
    if (i == inks.end()) {
        int a = 0, b = 0, c = 0, d = 0;
        stbtt_GetGlyphBox(info, glyph(code), &a, &b, &c, &d);
        float s = stbtt_ScaleForMappingEmToPixels(info, 16), x = start(code) * 16;
        i = inks.insert({code, {x + a * s, x + c * s + THICK * 16}}).first;
    }
    l = i->second.first;
    r = i->second.second;
}
const TypeFace::Letter *TypeFace::letter(int code, float size, bool bold) {
    int g = glyph(code);
    if (!g)
        return nullptr;
    int S = std::max(6, std::min(400, (int)(size + .5f)));
    uint64_t key = (uint64_t)code << 12 | S << 1 | (int)bold;
    auto i = made.find(key);
    if (i != made.end())
        return &i->second;
    if (made.size() > 4000)
        made.clear();
    Letter &o = made[key];
    o.size = S;
    float s = stbtt_ScaleForMappingEmToPixels(info, (float)S), tx = THICK * S + (bold ? BOLD * S : 0), ty = FLAT * S;
    float x0 = start(code) * S;
    float y0 = BASE * S;
    int bx, by, ex, ey;
    stbtt_GetGlyphBitmapBox(info, g, s, s, &bx, &by, &ex, &ey);
    int off = std::max(1, (int)(S / 16.f + .5f)), W = ex - bx + (int)ceilf(tx) + 3, H = ey - by + (int)ceilf(ty) + 3;
    if (ex <= bx || ey <= by) // a space
        return &o;
    float fx = x0 - floorf(x0), fy = y0 - floorf(y0);
    int ix = (int)floorf(x0) + bx - 1, iy = (int)floorf(y0) + by - 1;
    std::vector<uint8_t> sum(W * H), one(W * H);
    int nx = 1 + (int)ceilf(tx), ny = 1 + (int)ceilf(ty);
    for (int j = 0; j < ny; j++)
        for (int k = 0; k < nx; k++) {
            float sx = fx + tx * k / std::max(1, nx - 1), sy = fy - ty / 2 + ty * j / std::max(1, ny - 1);
            float px = floorf(sx), py = floorf(sy);
            std::fill(one.begin(), one.end(), 0);
            int X = 1 + (int)px, Y = 1 + (int)py;
            if (X < 0 || Y < 0 || X >= W || Y >= H)
                continue;
            stbtt_MakeGlyphBitmapSubpixel(info, &one[Y * W + X], W - X, H - Y, W, s, s, sx - px, sy - py, g);
            for (size_t q = 0; q < sum.size(); q++)
                sum[q] = std::max(sum[q], one[q]);
        }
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
    o.x = (float)ix;
    o.y = (float)iy;
    return &o;
}
