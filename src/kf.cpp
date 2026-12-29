#include "kf.h"
#include <cstring>
#include <cmath>
#include <algorithm>
#include <ctime>
static float scaleOf(int p) {
    float k = p * 0.01f;
    if (p > 100)
        return k;
    float s = 0;
    for (int i = 0; i < 5; i++)
        if (s + 1.f / (1 << i) <= k)
            s += 1.f / (1 << i);
    return s;
}
static std::string cstr(const uint8_t *p, size_t mx) {
    std::string s;
    for (size_t i = 0; i < mx && p[i]; i++)
        if (p[i] != '\r')
            s += (char)p[i];
    return s;
}
static bool two(unsigned char c) {
    return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc);
}
// ---------------------------------------------------------------- the file
bool KField::start(Disc &d, Sound &s, const Keys &k, const std::string &file, std::string &err) {
    disc = &d;
    snd = &s;
    key = k;
    name = file;
    err = "King's Field Additional was not found on the disc";
    Bytes h;
    if (!d.part(name, 0, 0x130, h))
        return false;
    uint8_t H[0x130];
    memcpy(H, &h[0], 16);
    decrypt(k, &h[16], 0x120, H + 16);
    if (memcmp(H + 16, "ADVP", 4)) {
        err = "this file is not King's Field Additional";
        return false;
    }
    blk = -1;
    blocks.clear();
    cache.clear();
    made.clear();
    common.clear();
    songs.clear();
    g = Game();
    g.title = cstr(H + 0x90, 48);
    tabEnd = rd32(H + 0x58);
    tabAt = rd32(H + 0x5c);
    if (tabAt >= tabEnd || tabEnd - tabAt > 1 << 24)
        return false;
    Bytes t;
    if (!d.part(name, tabAt, tabEnd - tabAt, t))
        return false;
    g.table.resize(t.size());
    decrypt(k, t.data(), t.size(), g.table.data());
    err = "damaged table";
    const uint8_t *w = at(tabAt, 0xd0);
    if (!w)
        return false;
    auto W = [&](int o) { return rd32(w + o); };
    const uint8_t *it = at(W(8), W(4) * 32);
    if (!it || W(4) > 20000)
        return false;
    for (uint32_t i = 0; i < W(4); i++, it += 32)
        g.items.push_back({cstr(it, 28), true, true, (int)rd32(it + 28)});
    const uint8_t *c = at(W(0x10), W(12) * 32);
    if (!c)
        return false;
    for (uint32_t i = 0; i < W(12); i++, c += 32)
        g.cmds.push_back({cstr(c, 26), rd16(c + 26), rd16(c + 28), rd16(c + 30)});
    {
        const uint8_t *q = at(W(0x14), 8);
        if (!q)
            return false;
        uint32_t n = rd32(q);
        const uint8_t *l = at(rd32(q + 4), 4 * n);
        if (!l || n > 20000)
            return false;
        for (uint32_t i = 0; i < n; i++) {
            const uint8_t *z = at(rd32(l + 4 * i), 1);
            g.texts.push_back(z ? cstr(z, g.table.size() - (z - g.table.data())) : "");
        }
    }
    shared = eventsAt(W(0x18));
    g.start = (int)W(0x20);
    for (int s = 0; s < 2; s++)
        for (int i = 0; i < 11; i++) {
            int v = rd16(w + 0x2c + 24 * s + 2 * i);
            commandOf[s][i] = v >> 1;
            commandOn[s][i] = v & 1;
        } // what each button does in the dungeon and beside a menu
    for (int i = 0; i < 9; i++) {
        g.sysSe[i] = (int16_t)rd16(w + 0x8c + 2 * i);
        g.sysVol[i] = w[0xa0 + i];
    }
    {
        const uint8_t *q = at(W(0x1c), 16);
        if (!q)
            return false;
        uint32_t n = rd32(q), l = rd32(q + 4);
        if (n > 9999)
            return false;
        for (uint32_t i = 0; i < n; i++) {
            const uint8_t *e = at(l + 16 * i, 16);
            if (!e)
                return false;
            blocks.push_back({rd32(e), rd32(e + 4), rd32(e + 8)});
        }
        if (blocks.empty())
            return false;
        Bytes b;
        if (!d.part(name, blocks.back().at, 16, b))
            return false;
        const uint8_t *last = at(blocks.back().at, 16, (int)blocks.size() - 1);
        nScenes = (int)blocks.back().first + (last ? rd16(last + 12) : 1);
    }
    // the status bar: pictures and texts chosen by the game's counters
    if (const uint8_t *p = at(W(0xac), 16)) {
        uint32_t n = rd32(p);
        if (const uint8_t *q = at(rd32(p + 4), 16 * n))
            for (uint32_t i = 0; i < n; i++, q += 16)
                g.groups.push_back({(int)rd32(q) | (rd16(q + 12) & 1) << 8, (int16_t)rd16(q + 4), (int16_t)rd16(q + 6),
                                    rd16(q + 8), rd16(q + 10)});
        if (const uint8_t *q = at(rd32(p + 8), 16)) {
            uint32_t sz = rd32(q), o = rd32(q + 4), m = rd32(q + 8), l = rd32(q + 12);
            if (const uint8_t *z = at(o, sz))
                gim_decode(z, sz, g.sub);
            for (uint32_t i = 0; i < m && i < 999; i++)
                if (const uint8_t *e = at(l + 16 * i, 16)) {
                    std::vector<Rect> r;
                    uint32_t c = rd32(e);
                    if (const uint8_t *z = at(rd32(e + 4), 8 * c))
                        for (uint32_t j = 0; j < c; j++, z += 8)
                            r.push_back({rd16(z), rd16(z + 2), rd16(z + 4), rd16(z + 6)});
                    g.rects.push_back(r);
                }
        }
        if (const uint8_t *q = at(rd32(p + 12), 16)) {
            uint32_t m = rd32(q), l = rd32(q + 4);
            for (uint32_t i = 0; i < m && i < 99; i++)
                if (const uint8_t *e = at(l + 16 * i, 16)) {
                    std::vector<int> r;
                    uint32_t c = rd32(e);
                    if (const uint8_t *z = at(rd32(e + 4), 2 * c))
                        for (uint32_t j = 0; j < c; j++)
                            r.push_back(rd16(z + 2 * j));
                    g.textLists.push_back(r);
                }
        }
    }
    if (!keepSound) {
        std::lock_guard<std::mutex> l(s.lock);
        s.waves.clear();
    }
    auto bank = [&](uint32_t o, uint32_t n, std::map<int, std::pair<uint32_t, uint32_t>> &out) {
        Bytes b;
        if (!n || !d.part(name, o, std::min<uint32_t>(n, 1 << 16), b) || memcmp(b.data(), "BND", 3))
            return;
        uint32_t c = rd32(&b[16]);
        for (uint32_t i = 0; i < c && 48 + 16 * i <= b.size(); i++) {
            const uint8_t *e = &b[32 + 16 * i];
            out[(int)rd32(e)] = {o + rd32(e + 4), rd32(e + 8)};
        }
    };
    bank(W(0xb4), W(0xb0), common);
    {
        uint32_t mo = rd32(H + 0x78), mn = rd32(H + 0x7c);
        Bytes b;
        if (mn >= 16 && mn < 1 << 20 && d.part(name, mo, mn, b)) {
            Bytes q(mn);
            decrypt(k, b.data(), mn, q.data());
            uint32_t c = rd32(&q[0]), l = rd32(&q[4]) - mo;
            for (uint32_t i = 0; i < c && l + 16 * (i + 1) <= mn; i++) {
                const uint8_t *e = &q[l + 16 * i];
                songs[(int)rd32(e)] = {rd32(e + 8), rd32(e + 4)};
            }
        }
    }
    if (!d.read("/PSP_GAME/USRDIR/Layout/SkinData/9000.SKN", g.skin) || g.skin.size() < 0x500) {
        uint32_t so = rd32(H + 0x70), sz = rd32(H + 0x74);
        Bytes b;
        if (sz > 1 << 22 || sz < 0x500 || !d.part(name, so, sz, b))
            return false;
        g.skin.resize(sz);
        decrypt(k, b.data(), sz, g.skin.data());
        if (memcmp(g.skin.data(), "SKIN", 4))
            return false;
    }
    if (!loadSkin(d, rd16(H + 0x22) < 22 ? rd16(H + 0x22) : 2, err))
        return false;
    {
        Bytes ic;
        char n[80];
        snprintf(n, 80, "/PSP_GAME/USRDIR/Layout/Cursor/icon_%02d.icn", rd16(H + 0x24));
        if (d.read(n, ic) && ic.size() > 0x80)
            gim_decode(&ic[0x80], ic.size() - 0x80, icon);
        tipX = tipY = 16;
        for (int x = 0; x < 32 && x < icon.w; x++) {
            int y = 0;
            while (y < 32 && y < icon.h && icon.at(x, y) >> 24 <= 128)
                y++;
            if (y < 32 && y < icon.h) {
                tipX = x;
                tipY = y;
                break;
            }
        }
    }
    {
        int plain = 0;
        for (auto &t : g.texts) {
            bool a = true;
            for (char c : t)
                if (c & 0x80)
                    a = false;
            plain += a;
        }
        english = plain * 2 > (int)g.texts.size();
    }
    cv = Shot();
    out = finished();
    err.clear();
    reset();
    return true;
}
const uint8_t *KField::at(uint32_t o, uint32_t n, int b) const {
    if (o >= tabAt && o < tabEnd)
        return o + (uint64_t)n <= tabEnd ? &g.table[o - tabAt] : nullptr;
    if (b < 0)
        b = blk;
    if (b < 0 || b >= (int)blocks.size())
        return nullptr;
    Loaded &l = loadBlock(b);
    uint32_t a = blocks[b].at;
    return o >= a && o - a + (uint64_t)n <= l.b.size() ? &l.b[o - a] : nullptr;
}
KField::Loaded &KField::loadBlock(int b) const {
    auto i = cache.find(b);
    if (i != cache.end()) {
        i->second.used = ++clock;
        return i->second;
    }
    while (cache.size() >= 6) {
        auto o = cache.begin();
        bool any = false;
        for (auto j = cache.begin(); j != cache.end(); ++j)
            if (j->first != blk && (!any || j->second.used < o->second.used)) {
                o = j;
                any = true;
            }
        if (!any)
            break;
        cache.erase(o);
    }
    Loaded &l = cache[b];
    l.used = ++clock;
    Bytes r;
    if (blocks[b].size < 1u << 27 && disc->part(name, blocks[b].at, blocks[b].size, r)) {
        l.b.resize(r.size());
        decrypt(key, r.data(), r.size(), l.b.data());
    }
    if (l.b.size() > 0x50) {
        uint32_t n = rd32(&l.b[0x40]), o = rd32(&l.b[0x44]);
        Bytes q;
        if (n && disc->part(name, o, std::min<uint32_t>(n, 1 << 16), q) && !memcmp(q.data(), "BND", 3)) {
            uint32_t c = rd32(&q[16]);
            for (uint32_t j = 0; j < c && 48 + 16 * j <= q.size(); j++) {
                const uint8_t *e = &q[32 + 16 * j];
                l.sounds[(int)rd32(e)] = {o + rd32(e + 4), rd32(e + 8)};
            }
        }
    }
    return l;
}
std::shared_ptr<Image> KField::pic(int b, int i) const {
    if (i < 0 || b < 0)
        return nullptr;
    Loaded &l = loadBlock(b);
    auto f = l.pics.find(i);
    if (f != l.pics.end())
        return f->second;
    auto m = std::make_shared<Image>();
    const uint8_t *h = at(blocks[b].at, 0x50, b);
    if (h && i < rd16(h + 10) + rd16(h + 12))
        if (const uint8_t *e = at(rd32(h + 0x18) + 16 * i, 16, b))
            if (const uint8_t *z = at(rd32(e + 8), rd32(e + 4), b)) {
                if (!memcmp(z, "MIG", 3))
                    gim_decode(z, rd32(e + 4), *m);
                else
                    jpg_decode(z, rd32(e + 4), *m);
            }
    return l.pics[i] = m;
}
int KField::blockOf(int s) const {
    int r = -1;
    for (size_t i = 0; i < blocks.size(); i++)
        if ((int)blocks[i].first <= s)
            r = (int)i;
    return s < 0 || s >= nScenes ? -1 : r;
}
std::string KField::blockTitle(int b) {
    const uint8_t *h = at(blocks[b].at, 0x50, b);
    return h ? cstr(h + 0x20, 32) : "";
}
const uint8_t *KField::record(int s) const {
    int b = blockOf(s);
    if (b < 0)
        return nullptr;
    const uint8_t *h = at(blocks[b].at, 0x50, b);
    if (!h)
        return nullptr;
    int n = rd16(h + 12);
    const uint8_t *l = at(rd32(h + 0x14), 4 * n, b);
    if (!l)
        return nullptr;
    for (int i = 0; i < n; i++) {
        const uint8_t *r = at(rd32(l + 4 * i), 0x88, b);
        if (r && (int)rd32(r + 4) == s)
            return r;
    }
    return nullptr;
}
std::vector<KField::Ev> KField::eventsAt(uint32_t p) const {
    std::vector<Ev> v;
    const uint8_t *h = p ? at(p, 8) : nullptr;
    if (!h)
        return v;
    uint32_t n = rd32(h);
    const uint8_t *l = n && n < 9999 ? at(rd32(h + 4), 4 * n) : nullptr;
    if (!l)
        return v;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a = rd32(l + 4 * i);
        const uint8_t *e = at(a, 0x44);
        if (!e)
            continue;
        v.push_back({a, rd16(e + 0x32), rd16(e + 0x34), rd16(e + 0x36), rd16(e + 0x38), rd16(e + 0x3a), rd32(e + 0x3c),
                     rd32(e + 0x40), e});
    }
    return v;
}
std::string KField::ktext(int id) const {
    if (id < 0)
        return "";
    if (id < 3000)
        return id < (int)g.texts.size() ? g.texts[id] : "";
    const uint8_t *r = record(scene);
    if (!r)
        return "";
    const uint8_t *h = at(rd32(r + 0x18), 8);
    if (!h || id - 3000 >= (int)rd32(h))
        return "";
    const uint8_t *l = at(rd32(h + 4) + 4 * (id - 3000), 4);
    if (!l)
        return "";
    uint32_t o = rd32(l);
    const uint8_t *z = at(o, 1);
    return z ? cstr(z, blocks[blk].at + cache[blk].b.size() - o) : "";
}
// numbers inside texts: #f[hex number of a counter]
std::string KField::filled(const std::string &s) const {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (two(s[i]) && i + 1 < s.size()) {
            o += s[i];
            o += s[++i];
            continue;
        }
        if (s[i] == '#' && i + 2 < s.size() && s[i + 1] == 'f' && s[i + 2] == '[') {
            size_t e = s.find(']', i);
            if (e != std::string::npos) {
                o += std::to_string(get2((int)strtol(s.substr(i + 3, e - i - 3).c_str(), nullptr, 16)));
                i = e;
                continue;
            }
        }
        o += s[i];
    }
    return o;
}
void KField::effect(int id, int vol, int tone, int times, int gap) {
    if (!snd->waves.count(id)) {
        std::pair<uint32_t, uint32_t> p;
        auto c = common.find(id);
        if (c != common.end())
            p = c->second;
        else {
            Loaded &l = loadBlock(blk);
            auto i = l.sounds.find(id);
            if (i == l.sounds.end()) {
                skipped[-id]++;
                return;
            }
            p = i->second;
        }
        Bytes b;
        if (p.second < 1 << 24 && disc->part(name, p.first, p.second, b)) {
            Bytes pad = b;
            std::lock_guard<std::mutex> l(snd->lock);
            snd->add(id, pad);
        }
    }
    snd->play(id, vol, tone, times, gap);
}
void KField::music(int id, int v, int outMs, int inMs) {
    auto i = songs.find(id);
    if (i == songs.end()) {
        Player::music(id, v, outMs, inMs);
        return;
    }
    Bytes b;
    if (i->second.second < 1u << 26 && disc->part(name, i->second.first, i->second.second, b)) {
        Bytes q(b.size());
        decrypt(key, b.data(), b.size(), q.data());
        snd->bgm(q, id, v, outMs, inMs);
    }
}
// ---------------------------------------------------------------- counters
int KField::get2(int v) const {
    if (v >= 0 && v < (int)vars.size())
        return vars[v];
    if (v >= 4000 && v < 4256)
        return tmp[v - 4000];
    return 0;
}
void KField::set2(int v, int x) {
    if (v >= 0 && v < (int)vars.size())
        vars[v] = x;
    else if (v >= 4000 && v < 4256)
        tmp[v - 4000] = x;
}
// ---------------------------------------------------------------- layers
void KField::clearLayer(int i) {
    if (i >= 0 && i < 64) {
        lay[i] = Layer();
        lay[i].on = 0;
    }
}
void KField::setFrame(El &e) {
    if (const uint8_t *p = at(e.frames + 8 * e.frame, 8)) {
        e.u = rd16(p);
        e.v = rd16(p + 2);
        e.w = rd16(p + 4);
        e.h = rd16(p + 6);
    }
}
void KField::makeLayer(const uint8_t *p) {
    int i = p[4] & 63;
    Layer &l = lay[i];
    clearLayer(i);
    const uint8_t *h = at(blocks[blk].at, 0x50);
    int d = rd16(p + 0x10);
    if (!h || d >= rd16(h + 8))
        return;
    const uint8_t *a = at(rd32(h + 0x10) + 4 * d, 4);
    if (!a)
        return;
    const uint8_t *q = at(rd32(a), 12);
    if (!q)
        return;
    int n = (int)rd32(q + 4);
    if (n <= 0 || n > 255)
        return;
    const uint8_t *list = at(rd32(q + 8), 4 * n);
    if (!list)
        return;
    l.on = 1;
    l.def = d;
    l.blk = blk;
    l.pic = (int)rd32(q);
    l.blend = p[5] & 3;
    l.ax = p[5] >> 2 & 3;
    l.ay = p[5] >> 4 & 3;
    l.fx = p[5] >> 6;
    l.fy = p[6] & 3;
    int f = p[7];
    l.x = num(f & 1, (int16_t)rd16(p + 8));
    l.y = num(f & 2, (int16_t)rd16(p + 10));
    l.sx = num(f & 4, (int16_t)rd16(p + 12)) * .01f;
    l.sy = num(f & 8, (int16_t)rd16(p + 14)) * .01f;
    l.angle = num(f & 16, (int16_t)rd16(p + 18));
    l.col = rd32(p + 0x14);
    l.tw = Tween();
    for (int j = 0; j < n; j++) {
        const uint8_t *e = at(rd32(list + 4 * j), 0x1c);
        if (!e)
            continue;
        El x = El();
        x.id = e[0];
        x.kind = rd16(e + 2);
        x.x = (int16_t)rd16(e + 4);
        x.y = (int16_t)rd16(e + 6);
        x.col = rd32(e + 8);
        if (x.kind == 0) {
            x.fx = e[1] & 1;
            x.fy = e[1] & 2;
            x.stop = e[1] & 4;
            x.loops = e[12];
            x.n = std::max<int>(1, e[13]);
            x.angle = (int16_t)rd16(e + 14);
            x.ms = (int)rd32(e + 0x14);
            x.frames = rd32(e + 0x18);
            int v = rd16(e + 16);
            if (v != 0xffff)
                x.frame = std::max(0, std::min(x.n - 1, get2(v)));
            setFrame(x);
        } else if (x.kind == 1) {
            x.shadow = e[1] & 1;
            x.var = rd16(e + 12);
            x.shade = rd32(e + 16);
        } else {
            x.plus = e[1] & 1;
            x.mode = e[1] >> 1 & 3;
            x.ax = e[1] >> 3 & 3;
            x.ay = e[1] >> 5 & 3;
            x.shadow = e[1] >> 7;
            x.var = rd16(e + 12);
            x.digits = rd16(e + 14) & 255;
            x.shade = rd32(e + 16);
        }
        l.el.push_back(x);
    }
}
static uint32_t mixc(uint32_t a, uint32_t b, float t) {
    uint32_t r = 0;
    for (int i = 0; i < 32; i += 8) {
        float x = a >> i & 255, y = b >> i & 255;
        r |= (uint32_t)std::max(0.f, std::min(255.f, x + (y - x) * t)) << i;
    }
    return r;
}
void KField::tick() {
    for (auto &l : lay)
        if (l.on) {
            Tween &t = l.tw;
            if (t.on) {
                t.t++;
                float k = 1;
                if (t.t < t.dur) {
                    float p = (float)t.t / t.dur;
                    k = std::max(0.f, std::min(1.f, p + t.ease / 314.15927f * sinf(p * 3.14159265f)));
                } else
                    t.on = 0;
                if (t.bits & 1) {
                    l.x = t.x0 + (t.x1 - t.x0) * k;
                    l.y = t.y0 + (t.y1 - t.y0) * k;
                }
                if (t.bits & 8) {
                    l.sx = t.sx0 + (t.sx1 - t.sx0) * k;
                    l.sy = t.sy0 + (t.sy1 - t.sy0) * k;
                }
                if (t.bits & 0x20)
                    l.angle = fmodf(t.a0 + (t.a1 - t.a0) * k, 360);
                if (t.bits & 6) {
                    uint32_t c = mixc(t.c0, t.c1, k);
                    if (t.bits & 4)
                        l.col = (l.col & 0xff000000) | (c & 0xffffff);
                    if (t.bits & 2)
                        l.col = (l.col & 0xffffff) | (c & 0xff000000);
                }
            }
            for (auto &e : l.el)
                if (e.kind == 0 && !e.stop && !(e.loops && e.done >= e.loops - 1 && e.frame >= e.n - 1)) {
                    if (++e.tick * 1000.f / 30 >= e.ms) {
                        e.tick = 0;
                        if (e.frame >= e.n - 1) {
                            e.frame = 0;
                            e.done++;
                        } else
                            e.frame++;
                        if (e.n > 1) {
                            int b = blk;
                            const uint8_t *p = at(e.frames + 8 * e.frame, 8, l.blk);
                            (void)b;
                            if (p) {
                                e.u = rd16(p);
                                e.v = rd16(p + 2);
                                e.w = rd16(p + 4);
                                e.h = rd16(p + 6);
                            }
                        }
                    }
                }
        }
}
void KField::background() {
    const uint8_t *r = record(scene);
    if (!r)
        return;
    int p = (int)rd32(r + 0x20);
    if (p < 0)
        return;
    if (r[0x76] & 4)
        for (int i = 1; i < 64; i++)
            clearLayer(i);
    clearLayer(0);
    Layer &l = lay[0];
    l.on = 1;
    l.def = -1;
    l.blk = blk;
    l.pic = p;
    l.blend = 1;
    l.sx = l.sy = 1;
    l.col = 0xffffffff;
    El e = El();
    e.col = 0xffffffff;
    e.w = 480;
    e.h = 272;
    e.n = 1;
    e.stop = true;
    l.el.push_back(e);
}
// ---------------------------------------------------------------- moving between scenes
void KField::change(int s, int f, int ms, uint32_t col, bool back) {
    int b = blockOf(s);
    if (b < 0 || !record(s)) {
        errors++;
        lastError = "no scene " + std::to_string(s);
        return;
    }
    remember(f && ms > 0 ? bare : out);
    if (b != blk)
        for (int i = 0; i < 64; i++)
            clearLayer(i);
    scene = s;
    blk = b;
    seen.insert(s);
    trail.push_back(std::to_string(s));
    if (trail.size() > 120)
        trail.erase(trail.begin(), trail.begin() + 60);
    const uint8_t *r = record(s);
    status = rd16(r + 0x56) != 0;
    win = Win();
    box2 = Box();
    block = NONE;
    button = false;
    wait = 0;
    waitLayer = -1;
    own = eventsAt(rd32(r + 0x1c));
    flashes = shake = 0;
    veil = veilTo = 0;
    if (!back) {
        background();
        frames.clear();
        queue2.clear();
        cmds2.clear();
        if (const uint8_t *t = at(rd32(r + 0x14), 0x28))
            if (t[0x24] == 1)
                allCommands();
        row = page = 0;
        direct = false;
        phase = 0;
        for (auto *v : {&own, &shared})
            for (auto &e : *v)
                if (e.flags == 1 && e.n > 1)
                    queue2.push_back({e.code, e.size, 0});
    }
    fx = ms > 0 ? f : 0;
    fxT = 0;
    fxMs = ms;
    fxCol = col;
    fxDir = fxDirNext;
    if (back && fx)
        block = MOVE;
    if (trace)
        printf("scene %d block %d fx %d\n", s, b, fx);
}
void KField::arrive() { // the current list of scripts is finished
    if (phase == 0) {
        phase = 1;
        for (auto *v : {&own, &shared})
            for (auto &e : *v)
                if (e.flags == 4 && e.n > 1)
                    queue2.push_back({e.code, e.size, 0});
        if (fx)
            block = MOVE;
    } else
        phase = 2;
}
// the same game in another language: every place and script lies at the same spot on both discs, so play goes on where
// it was
bool KField::swapDisc(Disc &d, std::string &err) {
    if (!swapReady())
        return false;
    int ui = saveUi, us = saveSel;
    Disc *old = disc;
    Bytes s = pack();
    Win w = win;
    std::string f = name;
    Keys k = key;
    keepSound = true;
    bool ok = start(d, *snd, k, f, err) && unpack(s);
    if (!ok) {
        std::string e;
        start(*old, *snd, k, f, e);
        unpack(s);
    }
    keepSound = false;
    win = w;
    if (win.on && win.text >= 0)
        win.s = wrap2(ktext(win.text), (int)(416 / win.scale));
    fx = 1;
    fxMs = 200;
    saveUi = ui;
    saveSel = us;
    return ok;
}
void KField::reset() {
    film.close();
    winInk = 0xffffffff;
    winShade = 0xff000000;
    vars.clear();
    for (auto &i : g.items)
        vars.push_back(i.init);
    memset(tmp, 0, sizeof tmp);
    frames.clear();
    queue2.clear();
    calls.clear();
    for (int i = 0; i < 64; i++)
        clearLayer(i);
    out = bare = before = plain = std::make_shared<Shot>();
    hudOff = 0;
    saveUi = 0;
    fx = 0;
    veil = 0;
    if (snd && !keepSound)
        snd->stopAll();
    change(g.start, 0, 0, 0);
}
// ---------------------------------------------------------------- scripts
bool KField::run1() { // false: stop for this moment
    Frame &f = frames.back();
    const uint8_t *p = f.pc + 4 <= f.size ? at(f.at + f.pc, 4) : nullptr;
    if (!p || !p[1] || f.pc + p[1] > f.size || !(p = at(f.at + f.pc, p[1]))) {
        frames.pop_back();
        return true;
    }
    int op = p[0];
    f.pc += p[1];
    if (trace)
        printf("  s%d %02x @%x+%x\n", scene, op, f.at, f.pc - p[1]);
    auto A = [&] { return num(p[6] != 0, (int)rd32(p + 8)); };
    auto B = [&] { return num(p[7] != 0, (int)rd32(p + 12)); };
    switch (op) {
        case 0x5c:
            frames.pop_back();
            break;
        case 0x1e:
            set2(rd16(p + 4), num(p[6] != 0, (int)rd32(p + 8)));
            break;
        case 0x23: {
            int v = rd16(p + 4);
            if (p[6] & 1)
                v = get2(v);
            int m = p[6] >> 4 & 3, x = (int)rd32(p + 8);
            set2(v, m == 2 ? x : m == 1 ? get2(get2(x)) : get2(x));
            break;
        }
        case 0x24:
            for (int a = rd16(p + 4), b = std::min<int>(rd16(p + 6), 4255); a <= b; a++)
                set2(a, (int)rd32(p + 8));
            break;
        case 0x44:
            set2(rd16(p + 4), !A());
            break;
        case 0x3c:
        case 0x3d:
        case 0x3e:
        case 0x3f:
        case 0x40:
        case 0x41:
        case 0x42:
        case 0x43:
        case 0x45:
        case 0x46:
        case 0x47:
        case 0x48:
        case 0x49:
        case 0x4a: {
            int a = A(), b = B(), r = 0;
            switch (op) {
                case 0x3c:
                    r = (int)((unsigned)a + b);
                    break;
                case 0x3d:
                    r = (int)((unsigned)a - b);
                    break;
                case 0x3e:
                    r = (int)((unsigned)a * b);
                    break;
                case 0x3f:
                    r = b && !(b == -1) ? a / b : b ? -a : 0;
                    break;
                case 0x40:
                    r = b && b != -1 ? a % b : 0;
                    break;
                case 0x41:
                    r = a & b;
                    break;
                case 0x42:
                    r = a | b;
                    break;
                case 0x43:
                    r = a ^ b;
                    break;
                case 0x45:
                    r = a == b;
                    break;
                case 0x46:
                    r = a != b;
                    break;
                case 0x47:
                    r = a < b;
                    break;
                case 0x48:
                    r = a > b;
                    break;
                case 0x49:
                    r = a <= b;
                    break;
                case 0x4a:
                    r = a >= b;
            }
            set2(rd16(p + 4), r);
            break;
        }
        case 0x4b: {
            int n = rd16(p + 6);
            set2(rd16(p + 4), (int)rd32(p + 8) + (n ? rand() % n : 0));
            break;
        }
        case 0x5a:
            f.pc = rd32(p + 4);
            break;
        case 0x5b:
            f.pc = rd32(p + (get2(rd16(p + 4)) ? 8 : 12));
            break;
        case 0x5d:
            wait = std::max(1, (int)(rd32(p + 4) * 30 / 1000));
            return false;
        case 0x85: {
            int id = rd16(p + 4);
            if (frames.size() >= 8)
                break;
            const uint8_t *h = at(blocks[blk].at, 0x50);
            uint32_t o = h ? rd32(h + 0x48) : 0;
            const uint8_t *l = o ? at(o, 8) : nullptr;
            int k = id - 5000;
            if (id >= 5000 && l && k < (int)rd32(l)) {
                const uint8_t *a = at(rd32(l + 4) + 4 * k, 4);
                const uint8_t *e = a ? at(rd32(a), 0x44) : nullptr;
                if (e) {
                    frames.push_back({rd32(e + 0x3c), rd32(e + 0x40), 0});
                    break;
                }
            }
            for (auto *v : {&own, &shared}) {
                bool hit = false;
                for (auto &e : *v)
                    if (e.id == id && (v == &own) == (id >= 3000)) {
                        frames.push_back({e.code, e.size, 0});
                        hit = true;
                        break;
                    }
                if (hit)
                    return true;
            }
            skipped[0x85]++;
            break;
        }
        case 0x0a:
        case 0x0b: {
            int s = (int)rd32(p + 4), t = rd16(p + 8);
            if (op == 0x0b) {
                if (calls.size() >= 16)
                    calls.erase(calls.begin());
                calls.push_back(
                    {scene, phase, frames, queue2, cmds2, std::vector<Layer>(lay, lay + 64), direct, row, page});
            }
            fxDirNext = t >> 4 & 15;
            change(s, t & 15, rd16(p + 10), rd32(p + 12));
            return false;
        }
        case 0x0c:
        case 0x0d: {
            int t = rd16(p + 4), ms = rd16(p + 6);
            uint32_t c = rd32(p + 8);
            if (calls.empty())
                break;
            Call k = calls.back();
            calls.pop_back();
            fxDirNext = t >> 4 & 15;
            if (op == 0x0d) {
                change(k.scene, t & 15, ms, c);
                return false;
            } // back, but as a new visit
            change(k.scene, t & 15, ms, c, true);
            for (int i = 0; i < 64; i++)
                lay[i] = k.lay[i];
            frames = k.frames;
            queue2 = k.queue;
            phase = k.phase;
            cmds2 = k.list;
            direct = k.menu;
            row = k.row;
            page = k.page;
            return false;
        }
        case 0x28:
        case 0x29: {
            win = Win();
            win.on = true;
            win.full = op == 0x28;
            int m = p[6];
            win.text = num(m & 0x40, rd16(p + 4));
            win.mode = m >> 4 & 3;
            win.wait = m & 1;
            win.scale = scaleOf(rd16(p + 8) ? rd16(p + 8) : 100);
            win.s = wrap2(ktext(win.text), (int)(416 / win.scale));
            win.frames = (int)(rd16(p + 10) * .03f);
            win.speed = m & 2 ? rdf(p + 12) : win.mode == 3 ? .1f : .5f;
            if (win.speed <= 0)
                win.speed = .1f;
            if (win.s.empty()) {
                win = Win();
                break;
            }
            effectSys(7);
            block = TEXT;
            return false;
        }
        case 0x2a:
            if (p[4])
                win = Win();
            break;
        case 0x2b:
            if (rd16(p + 4) == 1) {
                winInk = rd32(p + 8);
                winShade = rd32(p + 12);
            }
            break;
        case 0x32:
        case 0x33: {
            int c = p[8] ? get2(rd16(p + 6)) : rd16(p + 6);
            if (rd16(p + 4) != 2 || c < 0 || c >= 4000)
                break;
            showCommand(c, op == 0x32);
            break;
        }
        case 0x83:
            direct = p[4] != 0;
            if (p[5])
                row = page = 0;
            break;
        case 0x84:
        case 0x86:
            break;
        case 0x64:
        case 0x65:
        case 0x66:
            ask2(p);
            block = DIALOG;
            return false;
        case 0x6e: {
            int t = rd16(p + 12);
            effect(rd16(p + 4), rd16(p + 6), (int16_t)rd16(p + 8), t & 31, rd16(p + 14));
            break;
        }
        case 0x6f:
            snd->stop(rd16(p + 4));
            break;
        case 0x70:
            snd->volume(rd16(p + 4), rd16(p + 6));
            break;
        case 0x71: {
            int id = rd16(p + 4), v = rd16(p + 6);
            uint32_t f = rd32(p + 8);
            if (snd->bgmId == id) {
                snd->bgmVolume(v);
                break;
            }
            music(id, v, f & 1 ? 0 : (int)(f >> 12), f & 2 ? 0 : (int)rd32(p + 12));
            break;
        }
        case 0x72:
            snd->bgmStop((int)rd32(p + 8));
            break;
        case 0x73:
            snd->bgmVolume((int)rd32(p + 4));
            break;
        case 0x74:
            break;
        case 0x82:
            reset();
            return false;
        case 0x8c:
        case 0x8d:
            veil = op == 0x8d;
            veilTo = 1 - veil;
            veilCol = rd32(p + 8);
            veilStep = 1000 / 30.f / std::max(1u, rd32(p + 4));
            flashes = 0;
            block = FADE;
            return false;
        case 0x8e:
            veilCol = rd32(p + 8);
            veil = 0;
            veilTo = 1;
            flashes = std::max<int>(1, rd16(p + 6));
            veilStep = 1000 / 30.f / std::max<int>(1, rd16(p + 4));
            break;
        case 0x8f:
            shakeW = p[4];
            shake = p[5] * 2;
            shakeMs = std::max<int>(1, rd16(p + 6));
            shakeT = 0;
            break;
        case 0xa0:
            makeLayer(p);
            break;
        case 0xa1: {
            int i = p[4] & 63;
            Layer &l = lay[i];
            if (!l.on)
                break;
            Tween t = Tween();
            int b = p[5], v = p[6];
            t.on = 1;
            t.bits = b;
            t.x0 = l.x;
            t.y0 = l.y;
            t.sx0 = l.sx;
            t.sy0 = l.sy;
            t.a0 = l.angle;
            t.c0 = l.col;
            t.sx1 = num(v & 16, (int16_t)rd16(p + 8)) * .01f;
            t.sy1 = num(v & 32, (int16_t)rd16(p + 10)) * .01f;
            t.x1 = num(v & 1, (int16_t)rd16(p + 12));
            t.y1 = num(v & 2, (int16_t)rd16(p + 14));
            int ms = (int)rd32(p + 16);
            t.dur = std::max(1, (int)ceilf((ms ? ms : 1000) * .03f - .001f));
            t.c1 = rd32(p + 20);
            {
                float a = num(v & 4, (int16_t)rd16(p + 24));
                int turns = num(v & 8, p[7]) * 360;
                t.a1 = a - l.angle >= 0 ? a + turns : a - turns;
            }
            t.ease = std::max(-100, std::min(100, num(v & 64, (int16_t)rd16(p + 26))));
            l.tw = t;
            if (b & 16) {
                waitLayer = i;
                return false;
            }
            break;
        }
        case 0xa2:
            std::swap(lay[p[4] & 63], lay[p[5] & 63]);
            break;
        case 0xa3:
            lay[p[5] & 63] = lay[p[4] & 63];
            clearLayer(p[4] & 63);
            break;
        case 0xa4:
            lay[p[5] & 63] = lay[p[4] & 63];
            break;
        case 0xa5:
            clearLayer(p[4] & 63);
            break;
        case 0xa6:
        case 0xa7:
        case 0xa8:
            for (auto &e : lay[p[6] & 63].el)
                if (e.id == p[7] && e.kind == op - 0xa6) {
                    if (op == 0xa6) {
                        if (p[5] & 1) {
                            e.x = (int16_t)rd16(p + 8);
                            e.y = (int16_t)rd16(p + 10);
                        }
                        if (p[4] & 8)
                            e.angle = (int16_t)rd16(p + 14);
                        if (p[4] & 0x80)
                            e.col = (e.col & 0xff000000) | (rd32(p + 20) & 0xffffff);
                        if (p[4] & 0x40)
                            e.col = (e.col & 0xffffff) | (rd32(p + 20) & 0xff000000);
                        e.fx = p[4] & 2;
                        e.fy = p[4] & 4;
                        if (p[4] & 0x10) {
                            e.done = 0;
                            e.loops = p[12];
                        }
                        if (p[4] & 0x20)
                            e.ms = (int)rd32(p + 16);
                        e.stop = p[4] & 1;
                    } else {
                        int m = p[4], co = op == 0xa7 ? 16 : 12;
                        int al = op == 0xa7 ? 2 : 1, rg = op == 0xa7 ? 4 : 2, ps = op == 0xa7 ? 8 : 4;
                        if (op == 0xa7 && m & 1)
                            e.var = num(m & 16, rd16(p + 12));
                        if (m & ps) {
                            e.x = (int16_t)rd16(p + 8);
                            e.y = (int16_t)rd16(p + 10);
                        }
                        uint32_t c = rd32(p + co), d = rd32(p + co + 4);
                        if (m & al) {
                            e.col = (e.col & 0xffffff) | (c & 0xff000000);
                            e.shade = (e.shade & 0xffffff) | (d & 0xff000000);
                        }
                        if (m & rg) {
                            e.col = (e.col & 0xff000000) | (c & 0xffffff);
                            e.shade = (e.shade & 0xff000000) | (d & 0xffffff);
                        }
                    }
                    break;
                }
            break;
        case 0x00:
            saveUi = 2;
            saveSel = 0;
            sure = -1;
            fromMenu = false;
            return false;
        case 0x01:
            saveUi = 1;
            saveSel = 0;
            sure = -1;
            fromMenu = false;
            return false;
        case 0x02:
            openScreen(3);
            fromMenu = false;
            return false;
        case 0x03:
            openScreen(4);
            fromMenu = false;
            return false;
        case 0x04:
            reset();
            return false;
        case 0x07: {
            FILE *f = clearFile.empty() ? nullptr : open_utf8(clearFile, true);
            bool ok = f != nullptr;
            if (f) {
                int n[2] = {0x31524c43, (int)vars.size()};
                ok = fwrite(n, 4, 2, f) == 2 && fwrite(vars.data(), 4, vars.size(), f) == vars.size();
                ok = fclose(f) == 0 && ok;
            }
            set2(rd16(p + 2), ok ? 1 : -1);
            if (!ok) {
                errors++;
                lastError = "clear data was not written";
            }
            break;
        } // the finished game, for Additional II
        case 0x08: {
            FILE *f = clearFile.empty() ? nullptr : open_utf8(clearFile);
            int n[2] = {0, 0};
            std::vector<int> v;
            if (f) {
                if (fread(n, 4, 2, f) == 2 && n[0] == 0x31524c43 && n[1] > 0 && n[1] < 20000) {
                    v.resize(n[1]);
                    if (fread(v.data(), 4, v.size(), f) != v.size())
                        v.clear();
                }
                fclose(f);
            }
            for (int a = rd16(p + 2), b = rd16(p + 4); a <= rd16(p + 6); a++, b++) {
                if (a < (int)v.size() && b < (int)vars.size())
                    vars[b] = v[a];
            }
            break;
        }
        case 0x09: {
            int c = 0;
            if (rd16(p + 2) == 1)
                c = savesFound();
            else if (FILE *f = clearFile.empty() ? nullptr : open_utf8(clearFile)) {
                c = 1;
                fclose(f);
            }
            set2(rd16(p + 4), c);
            break;
        }
        case 0xaa: {
            char n[80];
            snprintf(n, 80, "/PSP_GAME/USRDIR/movie/movie%03d.pmf", rd16(p + 4));
            if (film.open(*disc, n, *snd)) {
                filmAge = 0;
                return false;
            }
            skipped[0xaa]++;
            break;
        }
        default:
            skipped[op]++;
            break;
    }
    return true;
}
bool KField::react(int cmd, int region) {
    auto look = [&](const std::vector<Ev> &v, size_t from) {
        for (size_t i = from; i < v.size(); i++) {
            const Ev &e = v[i];
            bool c = e.flags & 0x400, r = e.flags & 0x100, t = e.flags & 0x200;
            if (!(c || r || t) || t)
                continue;
            if (c ? e.cmd != cmd : cmd >= 0)
                continue;
            if (r && (region < 0 || !(e.mask[region >> 3] >> (7 - (region & 7)) & 1)))
                continue;
            if (e.n < 2)
                return true;
            frames.push_back({e.code, e.size, 0});
            return true;
        }
        return false;
    };
    return look(own, 3) || look(shared, 2);
}
// ---------------------------------------------------------------- text window and questions
void KField::stepText(const Input &in) {
    bool press = in.ok || in.click;
    if (win.stage == 0) {
        win.pos += win.speed;
        bool all = win.mode == 1 || win.pos >= (win.mode == 3 ? 1 : count(win.s)) || (press && win.wait);
        if (all) {
            win.pos = 1e9f;
            win.stage = 1;
        }
        return;
    }
    if (win.full ? press || --win.frames <= 0 : win.wait ? press : --win.frames <= 0) {
        win.stage = 2;
        block = NONE;
        if (win.wait && !win.full)
            effectSys(7);
    }
}
void KField::layout(int yp, int xp, bool fixed) {
    Box &b = box2;
    float mw = 0, th = 0, qh = 0;
    if (!b.q.empty()) {
        mw = wide(b.q);
        qh = tall(b.q);
        th = qh;
    }
    b.oh.clear();
    for (auto &o : b.o) {
        mw = std::max(mw, wide(o) + 16);
        float h = tall(o);
        b.oh.push_back(h);
        th += h + 3;
    }
    if (!fixed) {
        b.w = mw * 1.2f + 20;
        b.h = std::max(18.f, std::max(16.f, b.q.empty() ? th : th + 16));
        b.x = xp == 0 ? 19 : xp == 2 ? 461 - b.w : 240 - b.w / 2;
        b.y = yp == 15 ? 136 - b.h / 2 : yp * 16;
        b.gap = 3;
    }
    b.x = floorf(b.x);
    b.y = floorf(b.y);
    b.w = floorf(b.w);
    b.h = floorf(b.h);
    if (fixed)
        b.gap = (b.h - th) / (b.o.size() + 1);
    b.qy = b.y + 8;
    b.oy = b.q.empty() ? b.y + b.gap : b.qy + qh + 8 + (fixed ? 0 : b.gap);
    if (fixed && b.o.empty() && !b.q.empty())
        b.qy = b.y + (b.h - qh) / 2;
}
void KField::ask2(const uint8_t *p) {
    box2 = Box();
    Box &b = box2;
    b.stage = 0;
    if (p[0] == 0x66) {
        if (!(p[4] & 1))
            b.q = wrap2(ktext(rd16(p + 8)), 440);
        b.dim = p[4] & 2;
        b.frame = p[4] & 4;
        b.cancel = true;
        b.align = p[5] >> 4 & 3;
        bool fx_ = p[4] & 0x20;
        if (fx_) {
            b.x = std::max(0, num(p[4] & 8, rd16(p + 12)));
            b.y = std::max(0, num(p[4] & 16, rd16(p + 14)));
            b.w = rd16(p + 16);
            b.h = rd16(p + 18);
        }
        layout(p[5] & 15, p[5] >> 6, fx_);
        return;
    }
    int n = std::min(5, p[4] >> 5);
    if (!(p[4] & 1))
        b.q = wrap2(ktext(rd16(p + 12)), 440);
    for (int i = 0; i < n; i++)
        b.o.push_back(ktext(rd16(p + 14 + 2 * i)));
    b.n = n;
    b.var = p[4] & 2 ? -1 : rd16(p + 8);
    b.dim = p[4] & 8;
    b.frame = p[4] & 16;
    b.cancel = p[4] & 4;
    b.align = p[5] >> 4 & 3;
    if (p[0] == 0x65) {
        b.x = std::max(0, num(p[6] & 1, rd16(p + 24)));
        b.y = std::max(0, num(p[6] & 2, rd16(p + 26)));
        b.w = rd16(p + 28);
        b.h = rd16(p + 30);
        layout(0, 0, true);
    } else {
        if (p[6] & 1) {
            b.timed = true;
            b.left = (int)(p[6] & 4 ? rd32(p + 24) * 30. : rd32(p + 24) * .03);
        }
        layout(p[5] & 15, p[5] >> 6, false);
    }
}
int KField::optionAt(float x, float y) const {
    float t = box2.oy;
    for (size_t i = 0; i < box2.o.size(); i++) {
        if (x >= box2.x && x < box2.x + box2.w && y >= t && y < t + box2.oh[i])
            return (int)i;
        t += box2.oh[i] + box2.gap;
    }
    return -1;
}
// ---------------------------------------------------------------- the player's turn
// The menu is a tree: pages of rows; a row carries a command, or leads to another page, or both. Scripts show and hide
// rows by their number.
const uint8_t *KField::folder(int p) const {
    const uint8_t *r = record(scene);
    if (!r)
        return nullptr;
    uint32_t b = rd32(r + 0x14);
    const uint8_t *l = at(b, 0x28);
    if (!l || p < 0 || p >= rd16(l + 0x1a))
        return nullptr;
    const uint8_t *o = at(b + 0x28 + 4 * p, 4);
    const uint8_t *g = o ? at(b + rd32(o), 16) : nullptr;
    return g && at(b + rd32(o), 16 + 8 * rd16(g + 2)) ? g : nullptr;
}
void KField::allCommands() {
    cmds2.clear();
    for (int p = 0; const uint8_t *g = folder(p); p++)
        for (int i = 0; i < rd16(g + 2); i++)
            cmds2.push_back(rd16(g + 16 + 8 * i));
    std::sort(cmds2.begin(), cmds2.end());
    cmds2.erase(std::unique(cmds2.begin(), cmds2.end()), cmds2.end());
}
std::vector<KField::Row> KField::menu() const {
    std::vector<Row> v;
    const uint8_t *g = folder(page);
    if (g)
        for (int i = 0; i < rd16(g + 2); i++) {
            const uint8_t *q = g + 16 + 8 * i;
            int x = rd16(q);
            if (!std::binary_search(cmds2.begin(), cmds2.end(), x))
                continue;
            Row w{x, (int16_t)rd16(q + 4), rd16(q + 6), q[2] != 0, ""};
            if (const Command *k = command(w.cmd))
                w.name = k->name;
            v.push_back(w);
        }
    return v;
}
void KField::showCommand(int x, bool on) {
    auto m = menu();
    int was = row >= 0 && row < (int)m.size() ? m[row].idx : -1;
    auto i = std::lower_bound(cmds2.begin(), cmds2.end(), x);
    bool has = i != cmds2.end() && *i == x;
    if (on && !has)
        cmds2.insert(i, x);
    if (!on && has)
        cmds2.erase(i);
    m = menu();
    row = 0;
    for (size_t j = 0; j < m.size(); j++)
        if (m[j].idx == was)
            row = (int)j;
}
void KField::moved(int to) {
    auto m = menu();
    if (to == row || to < 0 || to >= (int)m.size())
        return;
    row = to;
    effectSys(2);
    const uint8_t *r = record(scene);
    const uint8_t *l = r ? at(rd32(r + 0x14), 0x28) : nullptr;
    if (!l)
        return;
    if ((int16_t)rd16(l + 0x1e) >= 0)
        set2(rd16(l + 0x1e), m[row].idx);
    if ((int16_t)rd16(l + 0x1c) >= 0)
        react(rd16(l + 0x1c), -1);
}
const Command *KField::command(int c) const {
    static Command k;
    if (c < 0)
        return nullptr;
    if (c >= 3000) {
        const uint8_t *r = record(scene);
        if (!r || c - 3000 >= rd16(r + 12))
            return nullptr;
        const uint8_t *q = at(rd32(r + 16) + 32 * (c - 3000), 32);
        if (!q)
            return nullptr;
        k = {cstr(q, 26), rd16(q + 26), rd16(q + 28), rd16(q + 30)};
        return &k;
    }
    return c >= 0 && c < (int)g.cmds.size() ? &g.cmds[c] : nullptr;
}
bool KField::regions() const {
    for (auto &e : own)
        if (e.flags & 0x100 && !(e.flags & 0x400))
            return true;
    return false;
}
bool KField::menuOn() const {
    const uint8_t *r = record(scene);
    return !direct && r && rd16(r + 0x58) == 0 && !cmds2.empty();
}
bool KField::idle() const {
    return phase == 2 && frames.empty() && queue2.empty() && block == NONE && !wait && waitLayer < 0 && !saveUi &&
           !film.playing();
}
bool KField::pointer() const {
    return idle() && !menuOn() && regions();
}
bool KField::regionOk(int r) const {
    const uint8_t *p = record(scene);
    return r >= 0 && p && !(p[0x24 + (r >> 3)] >> (7 - (r & 7)) & 1);
}
int KField::regionAt2(float x, float y) const {
    const uint8_t *p = record(scene);
    if (!p || x < 0 || y < 0 || x >= 480 || y >= 272)
        return -1;
    int R = rd16(p + 8), C = rd16(p + 10), r = (int)(y * R / 272) * C + (int)(x * C / 480);
    return r < 400 ? r : -1;
}
void KField::menuBox(float &l, float &t, float &r, float &b) const {
    const uint8_t *s = &g.skin[0x90];
    float x = (int16_t)rd16(s), y = (int16_t)rd16(s + 2), w = rd16(s + 4), h = rd16(s + 6), iw = rd16(s + 12);
    float m = 0;
    for (auto &e : menu())
        m = std::max(m, wide(e.name));
    float need = m * scaleOf(rd16(s + 0x18)) + 16, more = std::max(0.f, need - iw);
    r = s[0x1b] ? x : x + w + more;
    l = r - w - more;
    t = y;
    b = y + h;
}
int KField::menuTop() const {
    int n = (int)menu().size(), v = g.skin[0x90 + 0x1a] ? 5 : 5;
    return std::max(0, std::min(row - v / 2, n - v));
}
void KField::effectSys(int i) {
    if (i < 9 && g.sysSe[i] >= 0)
        effect(g.sysSe[i], g.sysVol[i], 0, 1, 0);
}
void KField::sound(int i) {
    static const int m[9] = {0, 1, 2, 0, 4, 5, 6, 7, 8};
    effectSys(m[i % 9]);
}
void KField::say2(int t) {
    if (!t || t == 0xffff)
        return;
    win = Win();
    win.on = true;
    win.s = wrap2(ktext(t), 416);
    win.mode = 1;
    win.wait = true;
    block = TEXT;
}
bool KField::buttons(Input &in, int s) { // s: 0 = walking and fighting, 1 = beside a menu
    int b = in.up                           ? 0
            : in.down                       ? 1
            : in.left                       ? 2
            : in.right                      ? 3
            : in.tabL                       ? 4
            : in.tabR                       ? 5
            : in.magic || in.items          ? 6
            : in.attack || (!s && in.click) ? 7 // the mouse button strikes in the dungeon
            : in.ok || in.click             ? 8
            : in.back                       ? 9
            : in.map                        ? 10
                                            : -1;
    if (b < 0 || !commandOn[s][b])
        return false;
    int c = commandOf[s][b];
    if (react(c, -1))
        return true;
    const Command *k = command(c);
    if (k && !s)
        say2(k->error);
    return false;
}
void KField::step(const Input &in) { // called 60 times a second; the game itself runs at 30
    Input &h = held;
    if (!h.click || in.click) {
        h.mouse = in.mouse;
        h.mx = in.mx;
        h.my = in.my;
    }
    h.sx = in.sx;
    h.sy = in.sy;
    h.wheel += in.wheel;
    for (auto m : {&Input::click, &Input::back, &Input::up, &Input::down, &Input::left, &Input::right, &Input::ok,
                   &Input::items, &Input::tabL, &Input::tabR, &Input::menu, &Input::attack, &Input::magic, &Input::map})
        h.*m = h.*m || in.*m;
    half = !half;
    if (half)
        return;
    Input u = h;
    held = Input();
    tick30(u);
}
void KField::tick30(Input &in) {
    Player::frame++;
    if (noteT)
        noteT -= std::min(noteT, 2);
    if (saveUi) {
        int was = saveUi;
        screen(in);
        if (was != 1 && !saveUi)
            held = Input();
        return;
    }
    if (film.playing()) {
        filmAge++;
        if (filmAge > 10 && (in.ok || in.back || in.click || in.map))
            film.close();
        else
            film.step(1 / 30.);
        if (!film.playing())
            held = Input();
        return;
    }
    tick();
    if (veil < veilTo) {
        veil = std::min(veilTo, veil + veilStep);
        if (veil >= veilTo && flashes > 0)
            veilTo = 0;
    } else if (veil > veilTo) {
        veil = std::max(veilTo, veil - veilStep);
        if (veil <= 0 && flashes > 0 && --flashes > 0)
            veilTo = 1;
    }
    if (shake > 0) {
        shakeT += 33;
        if (shakeT >= shakeMs) {
            shakeT = 0;
            shake--;
        }
    }
    if (hudOff > 0)
        hudOff--;
    if (block == MOVE) {
        fxT += 1000 / 30.;
        if (fxT < fxMs)
            return;
        fx = 0;
        block = NONE;
        hudOff = 2;
    }
    if (block == FADE) {
        if (veil != veilTo)
            return;
        block = NONE;
    }
    if (wait) {
        if (--wait > 0)
            return;
    }
    if (waitLayer >= 0) {
        if (lay[waitLayer].on && lay[waitLayer].tw.on)
            return;
        waitLayer = -1;
    }
    auto used = [&] {
        in.click = in.ok = in.back = in.up = in.down = in.left = in.right = in.items = in.tabL = in.tabR = in.attack =
            in.magic = in.map = false;
    };
    if (block == TEXT) {
        stepText(in);
        used();
        if (block == TEXT)
            return;
    }
    if (block == DIALOG) {
        Box &b = box2;
        if (b.stage == 0) {
            b.a += .13333334f;
            if (b.a >= 1) {
                b.a = 1;
                b.stage = 1;
            }
            return;
        }
        if (b.stage == 2) {
            b.a -= .13333334f;
            if (b.a > 0)
                return;
            int r = b.result, v = b.var;
            b = Box();
            if (v >= 0)
                set2(v, r);
            block = NONE;
            return;
        }
        int n = (int)b.o.size();
        if (n > 1) {
            if (in.up)
                b.sel = (b.sel + n - 1) % n, effectSys(2);
            if (in.down)
                b.sel = (b.sel + 1) % n, effectSys(2);
        }
        bool hit = in.ok;
        if (in.mouse) {
            int o = optionAt(in.mx, in.my);
            if (o >= 0) {
                if (o != b.sel)
                    b.sel = o, effectSys(2);
                hit = hit || in.click;
            } else if (!n)
                hit = hit || in.click;
        }
        if (b.timed && --b.left <= 0) {
            b.result = -1;
            b.stage = 2;
        } else if (hit) {
            b.result = b.sel + 1;
            b.stage = 2;
            effectSys(0);
        } else if (in.back && b.cancel) {
            b.result = 0;
            b.stage = 2;
        }
        return;
    }
    bool ran = false;
    for (int guard = 0;;) {
        if (frames.empty()) {
            if (!queue2.empty()) {
                frames.push_back(queue2.front());
                queue2.erase(queue2.begin());
            } else if (phase < 2) {
                arrive();
                if (block != NONE)
                    return;
                continue;
            } else {
                if (ran)
                    break;
                ran = true;
                for (auto *v : {&own, &shared})
                    for (auto &e : *v)
                        if (e.flags == 2 && e.n > 1)
                            queue2.push_back({e.code, e.size, 0});
                if (queue2.empty())
                    break;
                continue;
            }
        }
        if (!run1())
            return;
        if (++guard > 300000) {
            errors++;
            lastError = "endless script in scene " + std::to_string(scene);
            frames.clear();
            queue2.clear();
            return;
        }
    }
    // input
    if (regions() && !menuOn()) {
        const uint8_t *p = record(scene);
        if (in.mouse) {
            cx = in.mx;
            cy = in.my;
        } else {
            cx += in.sx * 6;
            cy += in.sy * 6;
            float dx = 480.f / rd16(p + 10), dy = 272.f / rd16(p + 8);
            if (in.left)
                cx -= dx;
            if (in.right)
                cx += dx;
            if (in.up)
                cy -= dy;
            if (in.down)
                cy += dy;
        }
        cx = std::max(0.f, std::min(479.f, cx));
        cy = std::max(0.f, std::min(271.f, cy));
        if ((in.ok || in.click) && react(-1, regionAt2(cx, cy))) {
            effectSys(0);
            return;
        }
        in.up = in.down = in.left = in.right = in.ok = in.click = false;
    }
    if (direct) {
        if (in.back && regions())
            if (const uint8_t *p = record(scene)) {
                int to = (int)rd32(p + 0x78);
                if (to != -1) {
                    effectSys(1);
                    change(to, 0, 0, 0);
                    return;
                }
            }
        buttons(in, 0);
        return;
    }
    if ((in.tabR || in.map) && !calls.empty()) { // the key that opened the status or the map closes it again
        int b = in.tabR ? 5 : 10;
        if (commandOn[1][b] && react(commandOf[1][b], -1))
            return;
        page = 0;
        in = Input();
        in.back = true;
    }
    if (menuOn()) {
        auto m = menu();
        int n = (int)m.size();
        row = std::max(0, std::min(row, n - 1));
        if (n) {
            if (in.up)
                moved((row + n - 1) % n);
            else if (in.down)
                moved((row + 1) % n);
            if (in.wheel)
                moved(std::max(0, std::min(n - 1, row - in.wheel)));
        }
        bool hit = in.ok && n;
        if (!frames.empty())
            return;
        if (in.mouse) {
            float l, t, r, b;
            menuBox(l, t, r, b);
            int i = (int)floorf((in.my - t - 11) / 22);
            if (in.mx >= l && in.mx < r && i >= 0 && i < 5 && in.my >= t + 11) {
                i += menuTop();
                if (i < n && in.click) {
                    moved(i);
                    hit = true;
                    if (!frames.empty())
                        return;
                }
            }
        }
        if (!hit) {
            if (in.back && page) {
                const uint8_t *g = folder(page);
                int up = g ? rd16(g + 10) : 0, at_ = g ? rd16(g + 8) : 0;
                page = g && rd16(g) ? up : 0;
                m = menu();
                row = 0;
                for (size_t j = 0; j < m.size(); j++)
                    if (m[j].idx == at_)
                        row = (int)j;
                effectSys(1);
                return;
            }
            in.up = in.down = in.left = in.right = in.click = false;
            if (buttons(in, 1) && in.back)
                effectSys(1);
            return;
        }
        effectSys(3);
        Row w = m[row];
        if (w.folder) {
            page = w.page;
            row = 0;
        }
        if (w.cmd < 0)
            return;
        if (!react(w.cmd, -1)) {
            const Command *k = command(w.cmd);
            if (k && !w.folder)
                say2(k->error);
        }
        return;
    }
    if (in.back && regions())
        if (const uint8_t *p = record(scene)) {
            int to = (int)rd32(p + 0x78);
            if (to != -1) {
                effectSys(1);
                change(to, 0, 0, 0);
                return;
            }
        } // places without a menu can name where Cancel leads
    buttons(in, 1);
}
// ---------------------------------------------------------------- saves
namespace {
struct Out {
    Bytes b;
    void i(int v) {
        for (int k = 0; k < 4; k++)
            b.push_back((uint8_t)(v >> (8 * k)));
    }
    void f(float x) {
        int v;
        memcpy(&v, &x, 4);
        i(v);
    }
    void s(const std::string &x) {
        i((int)x.size());
        b.insert(b.end(), x.begin(), x.end());
    }
};
struct In {
    const Bytes &b;
    size_t p = 0;
    bool bad = false;
    int i() {
        if (p + 4 > b.size()) {
            bad = true;
            return 0;
        }
        int v = (int)rd32(&b[p]);
        p += 4;
        return v;
    }
    float f() {
        int v = i();
        float x;
        memcpy(&x, &v, 4);
        return x;
    }
    std::string s() {
        int n = i();
        if (bad || n < 0 || p + n > b.size()) {
            bad = true;
            return "";
        }
        std::string x((const char *)&b[p], n);
        p += n;
        return x;
    }
    int n(int mx) {
        int v = i();
        if (v < 0 || v > mx) {
            bad = true;
            return 0;
        }
        return v;
    }
};
} // namespace
Bytes KField::pack() const {
    Out o;
    o.i(0x31535641);
    o.s(g.title);
    char d[40];
    time_t t = time(nullptr);
    strftime(d, 40, "%Y-%m-%d %H:%M", localtime(&t));
    {
        std::string place;
        for (auto &q : g.groups)
            if ((q.type & 255) == 2 && place.empty() && q.list < (int)g.textLists.size()) {
                int v = q.type >> 8 ? get2(q.var) : q.var;
                auto &t = g.textLists[q.list];
                if (v >= 0 && v < (int)t.size())
                    place = ktext(t[v]);
            }
        o.s(std::string(d) + "  " + (place.empty() ? const_cast<KField *>(this)->blockTitle(blk) : place));
    }
    o.i(3);
    o.i((int)vars.size());
    for (int v : vars)
        o.i(v);
    for (int v : tmp)
        o.i(v);
    auto F = [&](const std::vector<Frame> &v) {
        o.i((int)v.size());
        for (auto &x : v) {
            o.i((int)x.at);
            o.i((int)x.size);
            o.i((int)x.pc);
        }
    };
    auto V = [&](const std::vector<int> &v) {
        o.i((int)v.size());
        for (int x : v)
            o.i(x);
    };
    auto L = [&](const Layer *a) {
        for (int i = 0; i < 64; i++) {
            const Layer &l = a[i];
            o.i(l.on);
            if (!l.on)
                continue;
            for (int x : {l.def, l.blk, l.pic, l.blend, l.ax, l.ay, l.fx, l.fy})
                o.i(x);
            for (float x : {l.x, l.y, l.sx, l.sy, l.angle})
                o.f(x);
            o.i((int)l.col);
            const Tween &w = l.tw;
            for (int x : {w.on, w.t, w.dur, w.ease, w.bits, (int)w.c0, (int)w.c1})
                o.i(x);
            for (float x : {w.x0, w.y0, w.x1, w.y1, w.sx0, w.sy0, w.sx1, w.sy1, w.a0, w.a1})
                o.f(x);
            o.i((int)l.el.size());
            for (auto &e : l.el)
                for (int x :
                     {e.id,         e.kind,        e.x,
                      e.y,          e.angle,       e.u,
                      e.v,          e.w,           e.h,
                      e.n,          e.frame,       e.loops,
                      e.done,       e.ms,          e.tick,
                      e.var,        e.digits,      e.mode,
                      e.ax,         e.ay,          (int)e.col,
                      (int)e.shade, (int)e.frames, e.fx | e.fy << 1 | e.stop << 2 | e.plus << 3 | e.shadow << 4})
                    o.i(x);
        }
    };
    o.i(scene);
    o.i(phase);
    o.i(direct);
    o.i(row);
    o.i(page);
    F(frames);
    F(queue2);
    V(cmds2);
    L(lay);
    o.i((int)calls.size());
    for (auto &c : calls) {
        o.i(c.scene);
        o.i(c.phase);
        F(c.frames);
        F(c.queue);
        V(c.list);
        L(c.lay.data());
        o.i(c.menu);
        o.i(c.row);
        o.i(c.page);
    }
    o.i(win.on ? win.full ? 2 : 1 : 0);
    o.s(win.on ? win.s : "");
    o.f(win.scale);
    o.i(snd->bgmId);
    o.i(snd->bgmVol);
    auto l = snd->loops();
    o.i((int)l.size());
    for (auto &x : l) {
        o.i(x.first);
        o.i(x.second);
    }
    return o.b;
}
bool KField::unpack(const Bytes &b) {
    In r{b};
    if (r.i() != 0x31535641 || r.s() != g.title)
        return false;
    r.s();
    int ver = r.i();
    if (ver != 2 && ver != 3)
        return false;
    std::vector<int> v(r.n(100000));
    for (int &x : v)
        x = r.i();
    if (v.size() != vars.size())
        return false;
    int t[256];
    for (int &x : t)
        x = r.i();
    auto F = [&] {
        std::vector<Frame> q(r.n(9999));
        for (auto &x : q) {
            x.at = (uint32_t)r.i();
            x.size = (uint32_t)r.i();
            x.pc = (uint32_t)r.i();
        }
        return q;
    };
    auto V = [&] {
        std::vector<int> q(r.n(9999));
        for (int &x : q)
            x = r.i();
        return q;
    };
    auto L = [&] {
        std::vector<Layer> a(64, Layer());
        for (auto &l : a) {
            l.on = r.i();
            if (!l.on || r.bad)
                continue;
            for (int *x : {&l.def, &l.blk, &l.pic, &l.blend, &l.ax, &l.ay, &l.fx, &l.fy})
                *x = r.i();
            if (l.blk < 0 || l.blk >= (int)blocks.size())
                r.bad = true;
            for (float *x : {&l.x, &l.y, &l.sx, &l.sy, &l.angle})
                *x = r.f();
            l.col = (uint32_t)r.i();
            Tween &w = l.tw;
            w = Tween();
            for (int *x : {&w.on, &w.t, &w.dur, &w.ease, &w.bits})
                *x = r.i();
            w.c0 = (uint32_t)r.i();
            w.c1 = (uint32_t)r.i();
            for (float *x : {&w.x0, &w.y0, &w.x1, &w.y1, &w.sx0, &w.sy0, &w.sx1, &w.sy1, &w.a0, &w.a1})
                *x = r.f();
            l.el.resize(r.n(255));
            for (auto &e : l.el) {
                for (int *x : {&e.id,    &e.kind,  &e.x,    &e.y,  &e.angle, &e.u,   &e.v,      &e.w,    &e.h,  &e.n,
                               &e.frame, &e.loops, &e.done, &e.ms, &e.tick,  &e.var, &e.digits, &e.mode, &e.ax, &e.ay})
                    *x = r.i();
                e.col = (uint32_t)r.i();
                e.shade = (uint32_t)r.i();
                e.frames = (uint32_t)r.i();
                int k = r.i();
                e.fx = k & 1;
                e.fy = k & 2;
                e.stop = k & 4;
                e.plus = k & 8;
                e.shadow = k & 16;
            }
        }
        return a;
    };
    int s = r.i(), ph = r.i(), di = r.i(), ro = r.i(), pa = ver > 2 ? r.i() : 0;
    auto fr = F(), qu = F();
    auto li = V();
    auto la = L();
    std::vector<Call> ca(r.n(16));
    for (auto &c : ca) {
        c.scene = r.i();
        c.phase = r.i();
        c.frames = F();
        c.queue = F();
        c.list = V();
        c.lay = L();
        c.menu = r.i();
        c.row = r.i();
        c.page = ver > 2 ? r.i() : 0;
    }
    int wo = r.i();
    std::string ws = r.s();
    float wc = r.f();
    int bg = r.i(), bv = r.i();
    std::vector<std::pair<int, int>> lp(r.n(64));
    for (auto &x : lp) {
        x.first = r.i();
        x.second = r.i();
    }
    if (r.bad || blockOf(s) < 0 || !record(s))
        return false;
    ShotPtr keep = out;
    change(s, 2, 600, 0, true);
    remember(keep);
    film.close();
    vars = v;
    memcpy(tmp, t, sizeof tmp);
    phase = ph;
    direct = di;
    row = ro;
    page = pa;
    frames = fr;
    queue2 = qu;
    cmds2 = li;
    for (int i = 0; i < 64; i++)
        lay[i] = la[i];
    calls = ca;
    if (ver < 3) {
        for (int &x : cmds2)
            if (x >= 3000)
                x -= 3000;
        for (auto &c : calls)
            for (int &x : c.list)
                if (x >= 3000)
                    x -= 3000;
    }
    if (wo) {
        win.on = true;
        win.full = wo == 2;
        win.s = ws;
        win.scale = wc;
        win.stage = 2;
        win.pos = 1e9f;
    }
    if (keepSound)
        return true;
    snd->stopAll();
    if (bg >= 0)
        music(bg, bv, 0, 500);
    for (auto &x : lp)
        effect(x.first, x.second, 0, 0, 0);
    return true;
}
// ---------------------------------------------------------------- drawing
void KField::quad(ImagePtr im, int u, int v, int w, int h, const Mat &m, float dx, float dy, float dw, float dh,
                  uint32_t col, int blend) {
    if (!(col >> 24) || w <= 0 || h <= 0 || dw == 0 || dh == 0)
        return;
    Op o;
    o.kind = Op::QUAD;
    o.im = im;
    o.u = u;
    o.v = v;
    o.w = w;
    o.h = h;
    o.m = m;
    o.x = dx;
    o.y = dy;
    o.dw = dw;
    o.dh = dh;
    o.col = col;
    o.add = blend == 2;
    cv.add(o);
}
void KField::skin(int i, float x, float y, float w, float h, uint32_t col) {
    const uint8_t *b = &g.skin[0];
    int n = (int)rd32(b + 8 + 0);
    (void)n;
    const uint8_t *e = &g.skin[rd32(b + 16) + 16 * i];
    int t = rd16(e);
    if (t > 2)
        return;
    quad(borrowed(tex[t]), rd16(e + 4), rd16(e + 6), rd16(e + 8), rd16(e + 10), Mat(), x, y, w, h, col, 1);
}
// letters: a tag #m[number] draws one of the font's small pictures, #c[RRGGBB] their color, #b makes them bold
struct Piece {
    int code;
    float x, y, k;
    uint32_t col;
    bool bold, natural = false; // with its own width
};
static std::vector<Piece> pieces(const std::string &s, uint32_t col, float *W = nullptr, float *H = nullptr) {
    std::vector<Piece> v;
    float x = 0, y = 0, k = 1, m = 0;
    uint32_t c = col;
    bool bold = false;
    for (size_t i = 0; i < s.size();) {
        unsigned char a = s[i];
        if (a == '\n') {
            x = 0;
            y += 16;
            i++;
            continue;
        }
        if (a == '#' && i + 1 < s.size() && s[i + 1] != '#') {
            char t = s[i + 1];
            i += 2;
            std::string g;
            if (i < s.size() && s[i] == '[') {
                size_t e = s.find(']', i);
                if (e != std::string::npos) {
                    g = s.substr(i + 1, e - i - 1);
                    i = e + 1;
                }
            }
            if (t == 'm') {
                if (!g.empty()) {
                    v.push_back({0x10000 | (int)(strtol(g.c_str(), nullptr, 16) & 255), x, y, k, c, false});
                    x += 16 * k;
                    m = std::max(m, x);
                }
            } else if (t == 'c') {
                if (g.empty())
                    c = col;
                else {
                    uint32_t q = (uint32_t)strtoul(g.c_str(), 0, 16);
                    c = (q >> 16 & 255) | (q & 0xff00) | (q & 255) << 16 | (col & 0xff000000);
                }
            } else if (t == 'b')
                bold = !bold;
            if (k <= 0)
                k = 1;
            continue;
        }
        int code = a;
        if (a == '#')
            i++;
        if (two(a) && i + 1 < s.size()) {
            code = a << 8 | (unsigned char)s[i + 1];
            i += 2;
        } else
            i++;
        v.push_back({code, x, y, k, c, bold});
        x += (code > 255 ? 16 : 8) * k;
        m = std::max(m, x);
    }
    if (W)
        *W = m;
    if (H)
        *H = y + 16;
    return v;
}
// Gives western letters their natural widths. What stands behind a wider gap, or has no letters in it, keeps its place,
// so columns and numbers stay below each other.
static void settle(std::vector<Piece> &v, TypeFace &f, float zoom, float *W) {
    float end = 0;
    auto cell = [](const Piece &q) { return q.code > 255 ? 16.f : 8.f; };
    auto blank = [](const Piece &q) { return q.code == ' ' || q.code == 0x8140; };
    for (size_t i = 0; i < v.size();) {
        if (blank(v[i])) {
            end = std::max(end, v[i].x + cell(v[i]));
            i++;
            continue;
        }
        size_t j = i, n = i; // i..j: one part of the line
        bool letters = false;
        for (; n < v.size() && v[n].y == v[i].y; n++) {
            if (blank(v[n]) && (v[n].code != ' ' || (n + 1 < v.size() && blank(v[n + 1]))))
                break;
            letters = letters || (v[n].code < 128 && isalpha(v[n].code));
            j = n + 1;
        }
        size_t next = j;
        while (next < v.size() && v[next].y == v[i].y && blank(v[next]))
            next++;
        bool last = next >= v.size() || v[next].y != v[i].y, first = i == 0 || v[i - 1].y != v[i].y;
        float from = v[i].x, own = v[j - 1].x + cell(v[j - 1]) - from, room = last ? own + 10 : v[next].x - from - 4,
              x = from;
        for (size_t q = i; q < j; q++) {
            Piece &p = v[q];
            int before = q > i ? v[q - 1].code : 0;
            bool open = p.code == '"' && (before == TypeFace::OPEN ? false : TypeFace::opens(before));
            if (open)
                p.code = TypeFace::OPEN;
            if (!letters)
                continue;
            p.natural = f.natural(p.code);
            p.x = x;
            x += first && q == i && open ? 8 // the following lines start below the first letter
                 : p.natural             ? f.advance(p.code, q + 1 < j ? v[q + 1].code : 0, zoom) + (p.bold ? .5f : 0)
                                         : cell(p);
        }
        if (!letters)
            x = from + own;
        else if (x - from > std::max(own, room)) {
            float less = (x - from - std::max(own, room)) / (j - i);
            for (size_t q = i; q < j; q++)
                v[q].x -= less * (q - i);
            x = from + std::max(own, room);
        }
        end = std::max(end, x);
        i = j;
    }
    if (W)
        *W = end;
}
float KField::wide(const std::string &s) const {
    float w;
    std::string t = filled(s);
    auto v = pieces(t, 0, &w);
    if (face && TypeFace::western(t))
        settle(v, *face, zoom, &w);
    return w;
}
int KField::tall(const std::string &s) const {
    return 16 * (1 + (int)std::count(s.begin(), s.end(), '\n'));
}
std::string KField::wrap2(const std::string &s0, int px) const {
    std::string s = filled(s0), o;
    auto p = pieces(s, 0);
    bool over = false;
    for (auto &q : p)
        if (q.x + (q.code > 255 ? 16 : 8) * q.k > px + .5f)
            over = true;
    while (!s.empty() && s.back() == '\n')
        s.pop_back();
    if (!over)
        return s;
    float x = 0, k = 1;
    for (size_t i = 0; i < s.size();) {
        unsigned char a = s[i];
        if (a == '\n') {
            x = 0;
            o += a;
            i++;
            continue;
        }
        if (a == '#' && i + 1 < s.size() && s[i + 1] != '#') {
            size_t j = i + 2;
            if (j < s.size() && s[j] == '[') {
                size_t e = s.find(']', j);
                if (e != std::string::npos) {
                    if (s[i + 1] == 'm')
                        x += 16;
                    j = e + 1;
                }
            }
            o += s.substr(i, j - i);
            i = j;
            continue;
        }
        int n = two(a) && i + 1 < s.size() ? 2 : 1;
        float w = (n == 2 ? 16 : 8) * k;
        if (x + w > px + .5f) {
            o += '\n';
            x = 0;
        }
        x += w;
        o += s.substr(i, n);
        i += n;
    }
    return o;
}
void KField::wordsAt(const std::string &s, const Mat &m, float x, float y, uint32_t col, uint32_t shade, int blend,
                     int limit) {
    if (s.empty() || !(col >> 24))
        return;
    if (face) {
        sharpWords(s, m, x, y, col, shade, blend, limit);
        return;
    }
    char kk[40];
    snprintf(kk, 40, "%08x%08x%d|", col | 0xff000000, shade, limit > 9999 ? 9999 : limit);
    std::string id = kk + s;
    auto &e = made[id];
    e.used = Player::frame;
    if (!e.im) {
        float w, h;
        auto v = pieces(s, col | 0xff000000, &w, &h);
        auto im = std::make_shared<Image>();
        im->w = (int)ceilf(w) + 2;
        im->h = (int)h + 2;
        im->px.assign((size_t)im->w * im->h, 0);
        for (int pass = 0; pass < 2; pass++) {
            if (!pass && !(shade >> 24))
                continue;
            int n = 0;
            for (auto &q : v) {
                if (n++ >= limit)
                    break;
                if (q.code == 0x8140 || q.code == ' ')
                    continue;
                uint32_t c = pass ? q.col : shade;
                const Bytes &C = ccm;
                int cn = rd16(&C[16]);
                uint32_t ro = rd32(&C[20]), go = rd32(&C[24]);
                int u, t, gw, gh, tp, pl;
                if (q.code >> 16) {
                    u = (q.code & 15) * 16;
                    t = (q.code >> 4 & 15) * 16;
                    gw = gh = 16;
                    tp = 1;
                    pl = 3;
                } else {
                    const uint8_t *z = nullptr;
                    for (int i = 0; i < cn; i++) {
                        const uint8_t *a = &C[ro + 12 * i];
                        uint32_t f = rd32(a), e_ = rd32(a + 4);
                        if ((uint32_t)q.code >= f && (uint32_t)q.code <= e_) {
                            z = &C[go + 24 * (rd32(a + 8) + q.code - f)];
                            break;
                        }
                    }
                    if (!z)
                        continue;
                    u = (int)(rdf(z) * 512 + .5f);
                    t = (int)(rdf(z + 4) * 512 + .5f);
                    gw = (int)(rdf(z + 8) * 512 + .5f) - u;
                    gh = (int)(rdf(z + 12) * 512 + .5f) - t;
                    int pg = rd16(z + 22);
                    tp = pg >> 2 & 1;
                    pl = pg & 3;
                }
                const Bytes &ix = fontIx[tp];
                int off = pass ? 0 : 1, W2 = (int)ceilf(gw * q.k), H2 = (int)ceilf(gh * q.k);
                for (int j = 0; j < H2; j++)
                    for (int i = 0; i < W2; i++) {
                        float al = 0;
                        if (q.k == 1)
                            al = (plt[pl * 256 + ix[(t + j) * 512 + u + i]] >> 24) / 255.f;
                        else {
                            for (int a = 0; a < 9; a++) {
                                int su = std::min(gw - 1, (int)((i + (a % 3 + .5f) / 3) / q.k)),
                                    sv = std::min(gh - 1, (int)((j + (a / 3 + .5f) / 3) / q.k));
                                al += (plt[pl * 256 + ix[(t + sv) * 512 + u + su]] >> 24) / 255.f / 9;
                            }
                        }
                        al *= (c >> 24) / 255.f;
                        if (al <= 0)
                            continue;
                        for (int bo = 0; bo < (q.bold ? 2 : 1); bo++) {
                            int X = (int)(q.x + .5f) + i + off + bo,
                                Y = (int)(q.y + (16 - 16 * q.k) / 2 + .5f) + j + off;
                            if (X < 0 || Y < 0 || X >= im->w || Y >= im->h)
                                continue;
                            uint32_t &d = im->px[(size_t)Y * im->w + X];
                            float da = (d >> 24) / 255.f, na = al + da * (1 - al);
                            uint32_t r = 0;
                            for (int b = 0; b < 24; b += 8)
                                r |= (uint32_t)(((c >> b & 255) * al + (d >> b & 255) * da * (1 - al)) / na + .5f) << b;
                            d = r | (uint32_t)(na * 255 + .5f) << 24;
                        }
                    }
            }
        }
        e.im = im;
        if (made.size() > 400)
            for (auto i = made.begin(); i != made.end();)
                if (i->second.used < Player::frame - 60)
                    i = made.erase(i);
                else
                    ++i;
    }
    auto im = made[id].im;
    if (im)
        quad(im, 0, 0, im->w, im->h, m, x, y, im->w, im->h, (col & 0xff000000) | 0xffffff, blend);
}
void KField::sharpWords(const std::string &s, const Mat &m, float x, float y, uint32_t col, uint32_t shade, int blend,
                        int limit) {
    float grow = sqrtf(fabsf(m.a * m.d - m.b * m.c)); // letters are made for the size they have on the screen
    const bool straight = m.b == 0 && m.c == 0 && m.a > 0 && fabsf(m.a - m.d) < .01f;
    const auto style = TypeFace::japanese(s) ? TypeFace::JAPANESE : TypeFace::PLAIN;
    int n = 0, last = 0;
    uint32_t A = col >> 24;
    float line = 0;
    auto v = pieces(s, col | 0xff000000);
    if (TypeFace::western(s))
        settle(v, *face, zoom, nullptr);
    for (auto &q : v) {
        if (n++ >= limit)
            break;
        int code = q.code == '"' && !q.natural && (q.y != line || TypeFace::opens(last)) ? TypeFace::OPEN : q.code;
        last = q.code;
        line = q.y;
        if (q.code == 0x8140 || q.code == ' ')
            continue;
        uint32_t ink = A << 24 | (q.col & 0xffffff), under = ((shade >> 24) * A / 255) << 24 | (shade & 0xffffff);
        float X = x + q.x, Y = y + q.y;
        float px = 0, py = 0, k = 1 / (grow * zoom);
        auto L = q.code >> 16 ? nullptr
                              : face->letter(code, q.natural ? TypeFace::NATURAL : style, q.bold, 16 / k,
                                             straight ? (X * m.a + m.x) * zoom : 0,
                                             straight ? (Y * m.d + m.y) * zoom : 0, px, py);
        if (L) {
            if (!L->body)
                continue;
            px = straight ? (px / zoom - m.x) / m.a : X + px * k;
            py = straight ? (py / zoom - m.y) / m.d : Y + py * k;
            for (int i = shade >> 24 ? 0 : 1; i < 2; i++) {
                auto &im = i ? L->body : L->shade;
                size_t had = cv.ops.size();
                quad(im, 0, 0, im->w, im->h, m, px, py, im->w * k, im->h * k, i ? ink : under, blend);
                if (cv.ops.size() > had)
                    cv.ops.back().text = true;
            }
        } else if (ImagePtr im = shape(q.code)) {
            if (shade >> 24)
                quad(im, 0, 0, im->w, im->h, m, X + 1, Y + 1, im->w, im->h, under, blend);
            for (int i = 0; i <= (int)q.bold; i++)
                quad(im, 0, 0, im->w, im->h, m, X + i, Y, im->w, im->h, ink, blend);
        }
    }
}
void KField::words(const std::string &s, float x, float y, float k, uint32_t col, uint32_t shade, int limit) {
    Mat m;
    m.a = m.d = k;
    m.x = floorf(x + .5f);
    m.y = floorf(y + .5f);
    wordsAt(s, m, 0, 0, col, shade, 1, limit);
}
uint32_t KField::skinColor(int o, float a) const {
    uint32_t c = rd32(&g.skin[o]);
    return (c & 0xffffff) | (uint32_t)((c >> 24) * a) << 24;
}
void KField::frame2(float x, float y, float w, float h, float a) {
    uint32_t c = (uint32_t)(a * 255) << 24 | 0xffffff;
    skin(29, x - 8, y - 8, w + 16, h + 16, c);
    float X = x - 16, Y = y - 16, R = x + w, B = y + h;
    skin(30, X, Y, 16, 16, c);
    skin(31, x, Y, 16, 16, c);
    if (w > 32)
        skin(32, x + 16, Y, w - 32, 16, c);
    skin(33, R - 16, Y, 16, 16, c);
    skin(34, R, Y, 16, 16, c);
    skin(35, X, B, 16, 16, c);
    skin(36, x, B, 16, 16, c);
    if (w > 32)
        skin(37, x + 16, B, w - 32, 16, c);
    skin(38, R - 16, B, 16, 16, c);
    skin(39, R, B, 16, 16, c);
    float e = std::min(16.f, h / 2);
    skin(40, X, y, 16, e, c);
    if (h > 32)
        skin(41, X, y + 16, 16, h - 32, c);
    skin(42, X, B - e, 16, e, c);
    skin(43, R, y, 16, e, c);
    if (h > 32)
        skin(44, R, y + 16, 16, h - 32, c);
    skin(45, R, B - e, 16, e, c);
}
void KField::paint() {
    cv = Shot();
    const float cX[3] = {0, 240, 480}, cY[3] = {0, 136, 272};
    static const int order[64] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                                  16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
                                  32, 33, 34, 35, 36, 37, 38, 39, 40, 61, 62, 63, 41, 42, 43, 44,
                                  45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60};
    float shx = shake > 0 ? (shake % 2 ? shakeW : -shakeW) : 0;
    for (int q = 0; q < 64; q++) {
        const Layer &l = lay[order[q]];
        if (!l.on)
            continue;
        auto im = l.pic >= 0 ? pic(l.blk, l.pic) : nullptr;
        if (l.pic >= 0 && (!im || !im->ok()))
            im = nullptr;
        float px_ = cX[l.ax > 2 ? 0 : l.ax], py = cY[l.ay > 2 ? 0 : l.ay];
        float t = l.angle * 3.14159265f / 180, c = cosf(t), s = sinf(t);
        if (l.angle == 0) {
            c = 1;
            s = 0;
        }
        // scale and turn round the anchor, then move
        Mat m;
        m.a = c * l.sx;
        m.b = -s * l.sx;
        m.c = s * l.sy;
        m.d = c * l.sy;
        m.x = px_ + l.x + shx - (m.a * px_ + m.b * py);
        m.y = py + l.y - (m.c * px_ + m.d * py);
        if (l.fx) {
            m.x += m.a * 480;
            m.y += m.c * 480;
            m.a = -m.a;
            m.c = -m.c;
        }
        if (l.fy) {
            m.x += m.b * 272;
            m.y += m.d * 272;
            m.b = -m.b;
            m.d = -m.d;
        }
        for (auto &e : l.el) {
            uint32_t col = 0;
            for (int i = 0; i < 32; i += 8)
                col |= std::min<uint32_t>(255, ((e.col >> i & 255) * (l.col >> i & 255) + 127) / 255) << i;
            if (!(col >> 24))
                continue;
            if (e.kind == 0) {
                if (l.pic >= 0 && !im)
                    continue;
                Mat n = m;
                n.x = m.a * e.x + m.b * e.y + m.x;
                n.y = m.c * e.x + m.d * e.y + m.y;
                if (e.angle) {
                    float a = e.angle * 3.14159265f / 180, C = cosf(a), S = sinf(a);
                    Mat o = n;
                    n.a = o.a * C + o.b * S;
                    n.b = -o.a * S + o.b * C;
                    n.c = o.c * C + o.d * S;
                    n.d = -o.c * S + o.d * C;
                }
                if (e.fx) {
                    n.x += n.a * e.w;
                    n.y += n.c * e.w;
                    n.a = -n.a;
                    n.c = -n.c;
                }
                if (e.fy) {
                    n.x += n.b * e.h;
                    n.y += n.d * e.h;
                    n.b = -n.b;
                    n.d = -n.d;
                }
                quad(im, e.u, e.v, e.w, e.h, n, 0, 0, e.w, e.h, col, l.blend);
            } else {
                std::string s;
                float x = e.x, y = e.y;
                if (e.kind == 1) {
                    s = filled(ktext(e.var));
                } else {
                    int v = get2(e.var);
                    char b[40];
                    int a = std::abs(v);
                    if (e.mode == 2)
                        snprintf(b, 40, "%0*d", std::min(12, e.digits), a);
                    else
                        snprintf(b, 40, "%d", a);
                    s = b;
                    if (v < 0)
                        s = "-" + s;
                    else if (e.plus)
                        s = "+" + s;
                    if (e.mode == 1)
                        while ((int)s.size() < std::min(12, e.digits))
                            s = " " + s;
                    float w = s.size() * 8.f;
                    if (e.ax == 1)
                        x -= w / 2;
                    else if (e.ax == 2)
                        x -= w;
                    if (e.ay == 1)
                        y -= 8;
                    else if (e.ay == 2)
                        y -= 16;
                }
                uint32_t sh = e.shadow ? e.shade : 0;
                uint32_t la = l.col >> 24;
                (void)la;
                wordsAt(s, m, x, y, col, sh, l.blend == 2 ? 2 : 1);
            }
        }
    }
    bare = plain = finished();
    if (phase == 0)
        return;
    if (veil > 0) {
        Shot now = cv;
        fill(0, 0, W_, 272, veilCol & 0xffffff, veil);
        bare = plain = finished();
        cv = now;
    }
    // the game takes the status bar and the menu away for as long as one place changes into the next with an effect
    bool hud = !(fx && block == MOVE) && !hudOff;
    float pulse = .5f + .5f * sinf(Player::frame / 30.f * 3.14159265f);
    if (hud && menuOn() && !box2.o.size() && (idle() || win.on || frames.size() || wait)) {
        float l, t, r, b;
        menuBox(l, t, r, b);
        const uint8_t *S = &g.skin[0x90];
        float k = scaleOf(rd16(S + 0x18));
        skin(page > 0, l, t, r - l, b - t);
        const uint8_t *rec = record(scene);
        std::string tab = rec ? cstr(rec + 0x5c, 26) : "";
        float th = rd16(S + 0x16);
        skin(8, l, b, r - l, th);
        if (tab != "\x81\x40")
            words(tab, (l + r) / 2 - wide(tab) * k / 2, b + th / 2 - 8 * k, k, skinColor(0x50), skinColor(0x58));
        auto M = menu();
        int top = menuTop();
        float il = l + (int16_t)rd16(S + 8) + 2, iw = r - l - 4, iy = t + 11;
        (void)il;
        for (int i = 0; i < 5; i++) {
            float y = iy + 22 * i, x = l + 2;
            bool any = top + i < (int)M.size(), on = any && top + i == row;
            if (!any)
                continue;
            skin((M[top + i].folder ? 4 : 2) + !on, x, y, iw, 22);
            float w = wide(M[top + i].name) * k;
            uint32_t c = on ? mixc(skinColor(0x50) | 0xff000000, skinColor(0x54) | 0xff000000, pulse)
                            : skinColor(0x50, .5f),
                     d = on ? mixc(skinColor(0x58) | 0xff000000, skinColor(0x5c) | 0xff000000, pulse)
                            : skinColor(0x58, .5f);
            words(M[top + i].name, x + iw / 2 - w / 2, y + 11 - 8 * k, k, c, d);
        }
        if (top > 0)
            skin(9, l + (r - l) / 2 - 6, iy - 8, 13, 8);
        if (top + 5 < (int)M.size())
            skin(10, l + (r - l) / 2 - 6, iy + 110, 13, 8);
    }
    if (hud && status) {
        const uint8_t *S = &g.skin[0xe0];
        float X = (int16_t)rd16(S), Y = (int16_t)rd16(S + 2);
        skin(24, X, Y, rd16(S + 4), rd16(S + 6));
        for (auto &q : g.groups) {
            int v = q.type >> 8 ? get2(q.var) : q.var, t = q.type & 255;
            if (t == 0) {
                if (q.list < (int)g.rects.size() && !g.rects[q.list].empty() && (v != 0xffff || !(q.type >> 8))) {
                    auto &R = g.rects[q.list];
                    int i = v == 0xffff ? 0 : v;
                    if (i >= 0 && i < (int)R.size())
                        quad(borrowed(g.sub), R[i].x, R[i].y, R[i].w, R[i].h, Mat(), X + q.x, Y + q.y, R[i].w, R[i].h,
                             0xffffffff, 1);
                }
            } else if (t == 2) {
                if (q.list < (int)g.textLists.size() && v >= 0 && v < (int)g.textLists[q.list].size())
                    words(filled(ktext(g.textLists[q.list][v])), X + q.x, Y + q.y, 1, skinColor(0x30), skinColor(0x38));
            } else if (t == 1)
                words(std::to_string(v), X + q.x, Y + q.y, 1, skinColor(0x30), skinColor(0x38));
        }
    }
    if (win.on && win.full) {
        Mat m;
        m.a = m.d = win.scale;
        m.x = 32;
        m.y = 28;
        uint32_t a = win.mode == 3 ? (uint32_t)(255 * std::min(1.f, win.pos)) : 255;
        int lim = win.mode == 0 ? (int)std::min(win.pos, 1e6f) : 1 << 30;
        float y = 0;
        size_t p0 = 0;
        while (p0 <= win.s.size() && y < 240) {
            size_t e = win.s.find('\n', p0);
            std::string one = win.s.substr(p0, e == std::string::npos ? std::string::npos : e - p0);
            int n = count(one);
            wordsAt(one, m, 0, y, a << 24 | (winInk & 0xffffff), a << 24 | (winShade & 0xffffff), 1, std::max(0, lim));
            lim = lim >= 1 << 29 ? lim : lim - n;
            y += 17;
            if (e == std::string::npos)
                break;
            p0 = e + 1;
        }
    } else if (win.on) {
        const uint8_t *S = &g.skin[0xd0];
        float X = (int16_t)rd16(S), Y = (int16_t)rd16(S + 2), w = rd16(S + 4), h = rd16(S + 6);
        skin(19, X, Y, w, h);
        float tx = X + (int16_t)rd16(S + 8), ty = Y + (int16_t)rd16(S + 10);
        std::string s = win.s;
        int lines = 1 + (int)std::count(s.begin(), s.end(), '\n');
        int lim = win.mode == 0 ? (int)std::min(win.pos, 1e6f) : 1 << 30;
        uint32_t a = win.mode == 3 ? (uint32_t)(255 * std::min(1.f, win.pos)) : 255;
        if (lines > 3) {
            int c = 0;
            std::vector<size_t> st{0};
            size_t shown = 0;
            int ln = 0;
            for (size_t i = 0; i < s.size() && c < lim;) {
                if (s[i] == '\n') {
                    ln++;
                    st.push_back(i + 1);
                    i++;
                    continue;
                }
                c++;
                i += two(s[i]) ? 2 : 1;
                shown = i;
            }
            (void)shown;
            int from = std::max(0, ln - 2);
            int skip = count(s.substr(0, st[from]));
            s = s.substr(st[from]);
            lim -= skip;
        }
        Mat m;
        m.a = m.d = win.scale;
        m.x = tx;
        m.y = ty;
        float y = 0;
        size_t p0 = 0;
        int L = 0;
        while (p0 <= s.size() && L < 3) {
            size_t e = s.find('\n', p0);
            std::string one = s.substr(p0, e == std::string::npos ? std::string::npos : e - p0);
            int n = count(one);
            wordsAt(one, m, 0, y, a << 24 | (winInk & 0xffffff), winShade | 0xff000000, 1,
                    lim >= n ? 1 << 30 : std::max(0, lim));
            lim -= n;
            y += 17;
            L++;
            if (e == std::string::npos)
                break;
            p0 = e + 1;
        }
        if (block == TEXT && win.stage == 1 && win.wait)
            sprite(Player::frame % 30 / 15 ? "V_SYS_BTN_MARU_PUSH" : "V_SYS_BTN_MARU", (int)(tx + rd16(S + 12)) - 16,
                   (int)(ty + rd16(S + 14)) - 16);
    }
    if (veil > 0)
        fill(0, 0, W_, 272, veilCol & 0xffffff, veil);
    if (box2.a > 0) {
        const Box &b = box2;
        uint32_t A = (uint32_t)(b.a * 255) << 24;
        if (b.dim) {
            for (int i = 0; i < 4; i++) {
                Mat m;
                if (!(i & 1)) {
                    m.a = -1;
                    m.x = 240;
                } else
                    m.x = 240;
                if (i < 2) {
                    m.d = 1;
                    m.y = 0;
                } else {
                    m.d = -1;
                    m.y = 272;
                }
                const uint8_t *e = &g.skin[rd32(&g.skin[16]) + 16 * 46];
                quad(borrowed(tex[2]), rd16(e + 4), rd16(e + 6), rd16(e + 8), rd16(e + 10), m, 0, 0, 240, 136,
                     A | 0xffffff, 1);
            }
        }
        if (b.frame)
            frame2(b.x, b.y, b.w, b.h, b.a);
        auto put = [&](const std::string &s, float y, uint32_t c) {
            float yy = y;
            size_t p0 = 0;
            while (true) {
                size_t e = s.find('\n', p0);
                std::string one = s.substr(p0, e == std::string::npos ? std::string::npos : e - p0);
                float w = wide(one), x = b.align == 0   ? b.x + 8
                                         : b.align == 2 ? b.x + b.w - 8 - w
                                                        : b.x + b.w / 2 - w / 2;
                words(one, x, yy, 1, c, A);
                yy += 16;
                if (e == std::string::npos)
                    break;
                p0 = e + 1;
            }
        };
        if (!b.q.empty())
            put(b.q, b.qy, A | 0xffffff);
        float y = b.oy;
        for (size_t i = 0; i < b.o.size(); i++) {
            if ((int)i == b.sel) {
                Mat m;
                quad(nullptr, 0, 0, 1, 1, m, b.x, y, b.w, b.oh[i], (uint32_t)(b.a * 160) << 24 | 0x000078, 1);
            }
            put(b.o[i], y, A | 0xffffff);
            y += b.oh[i] + b.gap;
        }
    }
    if (pointer() && icon.ok()) {
        int f = (int)(Player::frame / 3 % 4);
        blit(borrowed(icon), f * 32, regionOk(regionAt2(cx, cy)) ? 0 : 32, 32, 32, cx - tipX, cy - tipY);
    }
}
int KField::savesFound() {
    int c = 0;
    for (int i = 1; i <= 8; i++)
        c += !slotName(i).empty();
    return c;
}
// Save, Load, Delete, Settings and Game Select share one window
void KField::screen(Input &in) {
    int n = saveUi == 4 ? (int)options.size() : saveUi == 5 ? (int)games.size() : 8;
    if (n < 1) {
        saveUi = 0;
        return;
    }
    saveSel = std::max(0, std::min(saveSel, n - 1));
    if (in.up)
        saveSel = (saveSel + n - 1) % n, sound(2);
    if (in.down)
        saveSel = (saveSel + 1) % n, sound(2);
    bool hit = in.ok;
    if (in.mouse)
        for (int i = 0; i < n; i++)
            if (in.mx >= 52 && in.mx < 428 && in.my >= 50 + i * rowHeight() && in.my < 50 + (i + 1) * rowHeight()) {
                if (saveSel != i)
                    saveSel = i;
                if (in.click)
                    hit = true;
            }
    if (sure != saveSel)
        sure = -1;
    int d = in.right || in.wheel > 0 ? 1 : in.left || in.wheel < 0 ? -1 : 0;
    if (saveUi == 4) {
        if (in.back) {
            saveUi = 0;
            sound(1);
            return;
        }
        if (hit)
            d = in.click && in.mx < 300 ? -1 : 1;
        if (d) {
            options[saveSel].change(d);
            sound(2);
        }
        return;
    }
    if (saveUi == 5) {
        if (hit || in.back) {
            if (hit)
                chosen = saveSel;
            saveUi = 0;
            sound(0);
        }
        return;
    }
    if (in.back) {
        saveUi = 0;
        sound(1);
        return;
    }
    if (!hit)
        return;
    bool there = !slotName(saveSel + 1).empty();
    if (saveUi != 2 && there && sure != saveSel) {
        sure = saveSel;
        sound(2);
        return;
    }
    if (saveUi == 1) {
        if (!save(saveSel + 1)) {
            errors++;
            lastError = "the save was not written";
            sound(8);
            return;
        }
        saveUi = 0;
        sound(0);
    } else if (!there)
        sound(8);
    else if (saveUi == 2) {
        if (!Player::load(saveSel + 1)) { // not our own load(), which reads a part of the disc
            errors++;
            lastError = "the save could not be read";
            sound(8);
            return;
        }
        saveUi = 0;
        sound(0);
    } else {
        remove_utf8(saveFile(saveSel + 1));
        sure = -1;
        sound(0);
    }
}
std::string KField::report() const {
    std::string s = state() + "\nerrors " + std::to_string(errors) + " " + lastError + "\nskipped";
    for (auto &x : skipped)
        s += " " + std::to_string(x.first) + "x" + std::to_string(x.second);
    s += "\nplaces";
    for (auto &x : trail)
        s += " " + x;
    s += "\ncounters";
    for (size_t i = 0; i < vars.size() && i < g.items.size(); i++)
        if (vars[i] != g.items[i].init)
            s += " " + std::to_string(i) + "=" + std::to_string(vars[i]);
    return s + "\n";
}
int KField::pictureCount() const {
    return 6 + (int)blocks.size() * 100;
}
ImagePtr KField::pictureAt(int i, std::string &name) {
    if (i < 6)
        return Player::pictureAt(i, name);
    i -= 6;
    int b = i / 100, k = i % 100;
    const uint8_t *h = b < (int)blocks.size() ? at(blocks[b].at, 0x50, b) : nullptr;
    if (!h || k >= rd16(h + 10) + rd16(h + 12))
        return nullptr;
    char t[20];
    snprintf(t, 20, "%03d_%02d", b, k);
    name = t;
    auto m = pic(b, k);
    return m && m->ok() ? m : nullptr;
}
void KField::drawSaves() {
    if (!saveUi)
        return;
    fill(0, 0, W_, 272, 0, .55f);
    frame2(48, 24, 384, 224, 1);
    static const char *const T[] = {"", "Save", "Load", "Delete Save Data", "Settings", "Game Select"};
    std::string t = T[std::min(5, saveUi)];
    words(t, 240 - wide(t) / 2, 28, 1, 0xffffffff, 0xff000000);
    int n = saveUi == 4 ? (int)options.size() : saveUi == 5 ? (int)games.size() : 8;
    for (int i = 0; i < n; i++) {
        float y = 52 + i * rowHeight();
        if (i == saveSel)
            quad(nullptr, 0, 0, 1, 1, Mat(), 52, y - 2, 376, 20, 0x7060a8d0, 1);
        if (saveUi == 4) {
            std::string v = options[i].value();
            words(options[i].name, 68, y, 1, 0xffffffff, 0xff000000);
            words("<", 300, y, 1, 0xffa0a0a0, 0xff000000);
            words(v, 358 - wide(v) / 2, y, 1, 0xffffffff, 0xff000000);
            words(">", 408, y, 1, 0xffa0a0a0, 0xff000000);
            continue;
        }
        if (saveUi == 5) {
            words(games[i], 240 - wide(games[i]) / 2, y, 1, 0xffffffff, 0xff000000);
            continue;
        }
        std::string s = slotName(i + 1);
        bool none = s.empty();
        if (i == sure)
            s = saveUi == 3 ? "Delete?" : "Overwrite?";
        words(std::to_string(i + 1), 60, y, 1, 0xffffffff, 0xff000000);
        words(none ? "---" : s, 84, y, 1, none ? 0xffa0a0a0 : 0xffffffff, 0xff000000);
    }
}
void KField::draw() {
    if (film.playing()) {
        cv = Shot();
        blit(film.image, 0, 0, W_, 272, 0, 0);
        bare = plain = finished();
        drawSaves();
        out = finished();
        return;
    }
    if (phase == 0 && !saveUi && block != TEXT && block != DIALOG)
        return; // the old picture stays until the new place is set up
    paint();
    if (fx && block == MOVE) {
        float t = (float)std::min(1., fxT / fxMs);
        ShotPtr now = finished();
        cv = Shot();
        if (fx == 2) {
            place(t < .5f ? before : now);
            fill(0, 0, W_, 272, fxCol & 0xffffff, t < .5f ? t * 2 : 2 - t * 2);
        } else if (fx >= 3 && fx <= 6) {
            place(now);
            if (fxDir == 0)
                place(before, 1, 0, 0, t * 480);
            else if (fxDir == 1)
                place(before, 1, 0, 0, 0, 0, (1 - t) * 480 + .001f);
            else if (fxDir == 2)
                place(before, 1, 0, 0, 0, t * 272);
            else
                place(before, 1, 0, 0, 0, 0, 480, (1 - t) * 272 + .001f);
        } else if (fx >= 9) {
            float whole = fxDir < 2 ? 480.f : 272.f,
                  s = (fxDir & 1 ? -1 : 1) * (zoom > 1 ? t * whole : floorf(t * whole)),
                  n = s + (fxDir & 1 ? whole : -whole);
            place(before, 1, fxDir < 2 ? s : 0, fxDir < 2 ? 0 : s);
            place(now, 1, fxDir < 2 ? n : 0, fxDir < 2 ? 0 : n);
        } else {
            place(before);
            place(now, t);
        }
        bare = finished();
    }
    drawSaves();
    if (!fx || block == MOVE || phase > 0)
        out = finished();
}
std::vector<Input> KField::choices() {
    std::vector<Input> v;
    auto at_ = [&](float x, float y) {
        Input i;
        i.mouse = i.click = true;
        i.mx = x;
        i.my = y;
        v.push_back(i);
    };
    if (block == DIALOG && box2.stage == 1) {
        float y = box2.oy;
        for (size_t i = 0; i < box2.o.size(); i++) {
            at_(box2.x + box2.w / 2, y + 4);
            y += box2.oh[i] + box2.gap;
        }
        if (box2.o.empty())
            at_(240, 136);
        return v;
    }
    if (!idle())
        return v;
    if (direct && !regions()) {
        for (auto m : {&Input::up, &Input::down, &Input::left, &Input::right, &Input::ok, &Input::ok, &Input::back,
                       &Input::attack, &Input::magic, &Input::tabL, &Input::tabR, &Input::map}) {
            Input i;
            i.*m = true;
            v.push_back(i);
        }
        return v;
    }
    if (menuOn()) {
        int n = (int)menu().size();
        for (int i = 0; i < n; i++) {
            Input k;
            if (i == row)
                k.ok = true;
            else if (i < row)
                k.up = true;
            else
                k.down = true;
            v.push_back(k);
        }
        Input k;
        k.ok = true;
        v.push_back(k);
        if (rand() % 4 == 0) {
            k = Input();
            k.back = true;
            v.assign(1, k);
        }
        return v;
    }
    if (regions()) {
        const uint8_t *p = record(scene);
        int R = rd16(p + 8), C = rd16(p + 10);
        for (auto &e : own)
            if (e.flags & 0x100) {
                std::vector<int> o;
                for (int r = 0; r < R * C && r < 400; r++)
                    if (e.mask[r >> 3] >> (7 - (r & 7)) & 1)
                        o.push_back(r);
                if (!o.empty()) {
                    int r = o[rand() % o.size()];
                    at_((r % C + .5f) * 480 / C, (r / C + .5f) * 272 / R);
                }
            }
        if (rand() % 6 == 0) {
            v.clear();
            Input i;
            i.back = true;
            v.push_back(i);
        }
    }
    if (v.empty()) {
        Input i;
        i.back = true;
        v.push_back(i);
    }
    return v;
}
std::string KField::state() const {
    char b[300];
    snprintf(b, 300,
             "scene %d block %d phase %d frames %zu queue %zu calls %zu stop %d wait %d layer %d direct %d menu %zu fx "
             "%d ui %d win %d/%d box %d veil %.2f",
             scene, blk, phase, frames.size(), queue2.size(), calls.size(), block, wait, waitLayer, direct,
             cmds2.size(), fx, saveUi, win.on, win.stage, box2.stage, veil);
    return b;
}
