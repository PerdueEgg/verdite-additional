#include "gpu.h"
#include <cmath>
void Gpu::forget() {
    for (auto &x : kept)
        SDL_DestroyTexture(x.second.t);
    kept.clear();
    for (auto t : layers)
        SDL_DestroyTexture(t);
    layers.clear();
}
// Every part of an image that is used gets a texture of its own, so that nothing of its neighbors comes in at the
// edges.
SDL_Texture *Gpu::texture(const Image &m, int u, int v, int w, int h, bool letters) {
    if (!m.id)
        m.id = ++ids;
    Kept &e = kept[{m.id, u, v, w, h}];
    e.used = frame;
    if (!e.t) {
        ImagePtr big = custom ? custom->get(m) : nullptr;
        const Image &s = big ? *big : m;
        int U = u, V = v, tw = w, th = h;
        if (big) { // the same part of the larger picture
            double fx = (double)s.w / m.w, fy = (double)s.h / m.h;
            U = (int)(u * fx + .5);
            V = (int)(v * fy + .5);
            tw = std::max(1, std::min(s.w, (int)((u + w) * fx + .5)) - U);
            th = std::max(1, std::min(s.h, (int)((v + h) * fy + .5)) - V);
            U = std::min(U, s.w - tw);
            V = std::min(V, s.h - th);
        }
        std::vector<uint32_t> p((size_t)tw * th);
        for (int y = 0; y < th; y++)
            for (int x = 0; x < tw; x++) {
                uint32_t c = s.at(U + x, V + y), a = c >> 24;
                if (a < 255)
                    c = ((c & 255) * a + 127) / 255 | ((c >> 8 & 255) * a + 127) / 255 << 8 |
                        ((c >> 16 & 255) * a + 127) / 255 << 16 | a << 24;
                p[(size_t)y * tw + x] = c;
            }
        // much larger than on the screen: halve it, or fine details flicker
        while (big && tw % 2 == 0 && th % 2 == 0 && tw >= 2 * w * k && th >= 2 * h * k) {
            for (int y = 0; y < th / 2; y++)
                for (int x = 0; x < tw / 2; x++) {
                    const uint32_t *q = &p[(size_t)y * 2 * tw + x * 2];
                    uint32_t c = 0;
                    for (int i = 0; i < 32; i += 8)
                        c |= ((q[0] >> i & 255) + (q[1] >> i & 255) + (q[tw] >> i & 255) + (q[tw + 1] >> i & 255) + 2) /
                                 4
                             << i;
                    p[(size_t)y * (tw / 2) + x] = c;
                }
            tw /= 2;
            th /= 2;
        }
        e.t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, tw, th);
        if (!e.t)
            return nullptr;
        e.custom = big != nullptr;
        SDL_UpdateTexture(e.t, nullptr, p.data(), tw * 4);
        SDL_SetTextureScaleMode(e.t, SDL_SCALEMODE_LINEAR);
        e.smooth = true;
    }
    bool want = smooth || letters || e.custom;
    if (e.smooth != want) {
        SDL_SetTextureScaleMode(e.t, want ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        e.smooth = want;
    }
    return e.t;
}
void Gpu::list(const Shot &s, float ox, float oy, float l, float t, float rr, float b, int deep) {
    for (auto &o : s.ops) {
        // the part of the window that may be drawn on
        float L = std::max(l, ox + o.l * k), T = std::max(t, oy + o.t * k), R = std::min(rr, ox + o.r * k),
              B = std::min(b, oy + o.b * k);
        if (R <= L || B <= T || (o.kind != Op::QUAD && o.a <= 0))
            continue;
        SDL_Rect c = {(int)floorf(L + .5f), (int)floorf(T + .5f), 0, 0};
        c.w = (int)floorf(R + .5f) - c.x;
        c.h = (int)floorf(B + .5f) - c.y;
        if (c.w <= 0 || c.h <= 0)
            continue;
        if (o.kind == Op::SHOT) {
            float x = ox + o.x * k, y = oy + o.y * k;
            if (o.a >= 1) {
                SDL_SetRenderClipRect(r, &c);
                SDL_FRect f = {(float)c.x, (float)c.y, (float)c.w, (float)c.h};
                SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
                SDL_FRect a = {x, y, 480 * k, 272 * k};
                if (SDL_GetRectIntersectionFloat(&a, &f, &f))
                    SDL_RenderFillRect(r, &f);
                list(*o.shot, x, y, L, T, R, B, deep);
                continue;
            }
            while ((int)layers.size() <= deep) {
                SDL_Texture *n = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET,
                                                   std::max(1, lw), std::max(1, lh));
                if (!n)
                    break;
                SDL_SetTextureBlendMode(n, SDL_BLENDMODE_BLEND);
                layers.push_back(n);
            }
            if ((int)layers.size() <= deep)
                continue;
            SDL_Texture *before = SDL_GetRenderTarget(r), *n = layers[deep];
            SDL_SetRenderTarget(r, n);
            SDL_SetRenderClipRect(r, nullptr);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
            SDL_RenderClear(r);
            list(*o.shot, x, y, L, T, R, B, deep + 1);
            SDL_SetRenderTarget(r, before);
            SDL_SetRenderClipRect(r, &c);
            SDL_SetTextureAlphaModFloat(n, o.a);
            SDL_RenderTexture(r, n, nullptr, nullptr);
            continue;
        }
        int u = o.u, v = o.v, w = o.w, h = o.h;
        float x = o.x, y = o.y, dw = o.kind == Op::QUAD ? o.dw : w, dh = o.kind == Op::QUAD ? o.dh : h;
        SDL_Texture *tx = nullptr;
        if (o.im) { // only what lies inside the image
            int u1 = std::min(u + w, o.im->w), v1 = std::min(v + h, o.im->h), u0 = std::max(0, u), v0 = std::max(0, v);
            if (u1 <= u0 || v1 <= v0)
                continue;
            float sx = dw / w, sy = dh / h;
            x += (u0 - u) * sx;
            y += (v0 - v) * sy;
            dw = (u1 - u0) * sx;
            dh = (v1 - v0) * sy;
            u = u0;
            v = v0;
            w = u1 - u0;
            h = v1 - v0;
            tx = texture(*o.im, u, v, w, h, o.text);
            if (!tx)
                continue;
        }
        float a = o.kind == Op::QUAD ? (o.col >> 24) / 255.f : std::min(1.f, o.a);
        SDL_FColor q = {(o.col & 255) / 255.f * a, (o.col >> 8 & 255) / 255.f * a, (o.col >> 16 & 255) / 255.f * a, a};
        if (o.kind == Op::TILE && o.im && !o.mono)
            q = {a, a, a, a};
        SDL_Vertex p[4];
        for (int i = 0; i < 4; i++) {
            float X = x + (i & 1 ? dw : 0), Y = y + (i & 2 ? dh : 0);
            p[i].position = {ox + (o.m.a * X + o.m.b * Y + o.m.x) * k, oy + (o.m.c * X + o.m.d * Y + o.m.y) * k};
            p[i].color = q;
            p[i].tex_coord = {i & 1 ? 1.f : 0.f, i & 2 ? 1.f : 0.f};
        }
        if (o.text && o.m.b == 0 && o.m.c == 0) { // letters stay clear: one point of theirs is one of the window's
            float W = p[1].position.x - p[0].position.x, H = p[2].position.y - p[0].position.y;
            if (fabsf(W - w) < 1.5f && fabsf(H - h) < 1.5f) {
                float X = floorf(p[0].position.x + .5f), Y = floorf(p[0].position.y + .5f);
                p[0].position = {X, Y};
                p[1].position = {X + w, Y};
                p[2].position = {X, Y + h};
                p[3].position = {X + w, Y + h};
            }
        }
        SDL_BlendMode bm = o.add ? SDL_BLENDMODE_ADD_PREMULTIPLIED : SDL_BLENDMODE_BLEND_PREMULTIPLIED;
        SDL_SetRenderClipRect(r, &c);
        if (tx)
            SDL_SetTextureBlendMode(tx, bm);
        else
            SDL_SetRenderDrawBlendMode(r, bm);
        static const int order[] = {0, 1, 2, 2, 1, 3};
        SDL_RenderGeometry(r, tx, p, 4, order, 6);
    }
}
void Gpu::draw(const Shot &s, const SDL_FRect &to) {
    frame++;
    int w, h;
    SDL_GetCurrentRenderOutputSize(r, &w, &h);
    if (w != lw || h != lh) {
        forget(); // enlarged pictures were made for the old size
        lw = w;
        lh = h;
    }
    k = to.w / 480;
    list(s, to.x, to.y, to.x, to.y, to.x + to.w, to.y + to.h, 0);
    SDL_SetRenderClipRect(r, nullptr);
    if (frame % 60 == 0)
        for (auto i = kept.begin(); i != kept.end();)
            if (i->second.used < frame - 180) {
                SDL_DestroyTexture(i->second.t);
                i = kept.erase(i);
            } else
                ++i;
}
