#include "draw.h"
#include <cmath>
static const int W = 480, H = 272;
typedef std::vector<uint32_t> Canvas;
static uint32_t mix(uint32_t a, uint32_t b, int k) {
    return (((a & 0xff00ff) * (256 - k) + (b & 0xff00ff) * k) >> 8 & 0xff00ff) |
           (((a & 0xff00) * (256 - k) + (b & 0xff00) * k) >> 8 & 0xff00) | 0xff000000;
}
static void tile(Canvas &cv, const Op &o) {
    const Image *m = o.im.get();
    int dx = (int)floorf(o.x), dy = (int)floorf(o.y);
    int x0 = std::max(0, (int)o.l - dx), x1 = std::min(o.w, (int)o.r - dx), y0 = std::max(0, (int)o.t - dy),
        y1 = std::min(o.h, (int)o.b - dy);
    if (m) {
        x0 = std::max(x0, -o.u);
        y0 = std::max(y0, -o.v);
        x1 = std::min(x1, m->w - o.u);
        y1 = std::min(y1, m->h - o.v);
    }
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            uint32_t c = o.col;
            float a = o.a;
            if (m) {
                uint32_t p = m->at(o.u + x, o.v + y);
                if (!o.mono)
                    c = p;
                a = (p >> 24) / 255.f * o.a;
            }
            if (a <= 0)
                continue;
            uint32_t &d = cv[(dy + y) * W + dx + x];
            int k = (int)(a * 256);
            d = k >= 256 ? c | 0xff000000 : mix(d, c, k);
        }
}
static void quad(Canvas &cv, const Op &o) {
    const Image *im = o.im.get();
    const Mat &m = o.m;
    const int u = o.u, v = o.v, w = o.w, h = o.h;
    const float dx = o.x, dy = o.y, dw = o.dw, dh = o.dh;
    const uint32_t col = o.col;
    float A = col >> 24;
    if (A <= 0 || w <= 0 || h <= 0 || dw == 0 || dh == 0)
        return;
    float det = m.a * m.d - m.b * m.c;
    if (fabsf(det) < 1e-9f)
        return;
    float X0 = 1e9f, Y0 = 1e9f, X1 = -1e9f, Y1 = -1e9f;
    for (int i = 0; i < 4; i++) {
        float x = dx + (i & 1 ? dw : 0), y = dy + (i & 2 ? dh : 0), X = m.a * x + m.b * y + m.x,
              Y = m.c * x + m.d * y + m.y;
        X0 = std::min(X0, X);
        X1 = std::max(X1, X);
        Y0 = std::min(Y0, Y);
        Y1 = std::max(Y1, Y);
    }
    int x0 = std::max(0, (int)floorf(X0)), x1 = std::min<int>(W, (int)ceilf(X1)), y0 = std::max(0, (int)floorf(Y0)),
        y1 = std::min(H, (int)ceilf(Y1));
    float ia = m.d / det, ib = -m.b / det, ic = -m.c / det, id = m.a / det;
    float cr = (col & 255) / 255.f, cg = (col >> 8 & 255) / 255.f, cb = (col >> 16 & 255) / 255.f, ca = A / 255.f;
    bool exact = m.b == 0 && m.c == 0 && fabsf(fabsf(m.a * dw) - w) < .01f && fabsf(fabsf(m.d * dh) - h) < .01f;
    float kx = w / dw, ky = h / dh;
    const uint32_t *src = im ? im->px.data() : nullptr;
    int IW = im ? im->w : 0, IH = im ? im->h : 0;
    for (int y = y0; y < y1; y++) {
        float py = y + .5f - m.y;
        for (int x = x0; x < x1; x++) {
            float px_ = x + .5f - m.x, lx = ia * px_ + ib * py - dx, ly = ic * px_ + id * py - dy;
            float su = lx * kx, sv = ly * ky;
            if (su < 0 || sv < 0 || su >= w || sv >= h)
                continue;
            float r = 255, g_ = 255, b = 255, a = 1;
            if (src) {
                if (exact) {
                    int sx = u + (int)su, sy = v + (int)sv;
                    if (sx >= IW || sy >= IH)
                        continue;
                    uint32_t c = src[sy * IW + sx];
                    a = (c >> 24) / 255.f;
                    if (a <= 0)
                        continue;
                    r = c & 255;
                    g_ = c >> 8 & 255;
                    b = c >> 16 & 255;
                } else {
                    float fu = su - .5f, fv = sv - .5f;
                    int iu = (int)floorf(fu), iv = (int)floorf(fv);
                    float tx = fu - iu, ty = fv - iv;
                    float R = 0, G = 0, B_ = 0, AA = 0;
                    for (int k = 0; k < 4; k++) {
                        int sx = u + std::max(0, std::min(w - 1, iu + (k & 1))),
                            sy = v + std::max(0, std::min(h - 1, iv + (k >> 1)));
                        if (sx >= IW || sy >= IH)
                            continue;
                        float q = (k & 1 ? tx : 1 - tx) * (k >> 1 ? ty : 1 - ty);
                        uint32_t c = src[sy * IW + sx];
                        float al = (c >> 24) / 255.f * q;
                        AA += al;
                        R += (c & 255) * al;
                        G += (c >> 8 & 255) * al;
                        B_ += (c >> 16 & 255) * al;
                    }
                    if (AA <= .001f)
                        continue;
                    a = AA;
                    r = R / AA;
                    g_ = G / AA;
                    b = B_ / AA;
                }
            }
            a *= ca;
            r *= cr;
            g_ *= cg;
            b *= cb;
            uint32_t &d = cv[y * W + x];
            float D0 = d & 255, D1 = d >> 8 & 255, D2 = d >> 16 & 255;
            float n0, n1, n2;
            if (o.add) {
                n0 = std::min(255.f, D0 + r * a);
                n1 = std::min(255.f, D1 + g_ * a);
                n2 = std::min(255.f, D2 + b * a);
            } else {
                n0 = D0 + (r - D0) * a;
                n1 = D1 + (g_ - D1) * a;
                n2 = D2 + (b - D2) * a;
            }
            d = 0xff000000 | (uint32_t)(n0 + .5f) | (uint32_t)(n1 + .5f) << 8 | (uint32_t)(n2 + .5f) << 16;
        }
    }
}
static void shot(Canvas &cv, const Op &o) {
    const Canvas &p = o.shot->pixels();
    int dx = (int)o.x, dy = (int)o.y, k = (int)(o.a * 256);
    for (int y = std::max(0, dy); y < std::min(H, H + dy); y++)
        for (int x = std::max(0, dx); x < std::min(W, W + dx); x++)
            if (x >= o.l && x < o.r && y >= o.t && y < o.b) {
                uint32_t &d = cv[y * W + x], c = p[(y - dy) * W + x - dx];
                d = k >= 256 ? c : mix(d, c, k);
            }
}
const std::vector<uint32_t> &Shot::pixels() const {
    if (done.empty()) {
        Canvas cv(W * H, 0xff000000);
        for (auto &o : ops)
            o.kind == Op::TILE ? tile(cv, o) : o.kind == Op::QUAD ? quad(cv, o) : shot(cv, o);
        done.swap(cv);
    }
    return done;
}
