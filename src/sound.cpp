#include "sound.h"
#include "at3/at3_decoders.h"
#include <cstring>
#include <cmath>
#include <algorithm>
void Sound::add(int id, const Bytes &b) {
    if (b.size() < 0x150 || memcmp(b.data(), "HVG ", 4))
        return;
    uint32_t body = rd32(&b[0x18]), size = rd32(&b[0x1c]);
    if (body + (uint64_t)size > b.size())
        return;
    Wave w;
    w.rate = rd16(&b[0x88]);
    if (w.rate < 4000 || w.rate > 48000)
        w.rate = 22050;
    static const int F[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    int a = 0, c = 0;
    uint32_t from = size >= 48 && !memcmp(&b[body], "VAGp", 4) ? 48 : 0; // the sound starts after a 48-byte label
    for (uint32_t o = from; o + 16 <= size; o += 16) {
        const uint8_t *p = &b[body + o];
        int sh = p[0] & 15, f = std::min(p[0] >> 4, 4), fl = p[1];
        if (fl == 7)
            break;
        if (fl & 4)
            w.loop = (int)w.s.size();
        for (int i = 0; i < 28; i++) {
            int n = p[2 + i / 2] >> (4 * (i & 1)) & 15;
            int v = (int16_t)(n << 12) >> sh;
            v += (a * F[f][0] + c * F[f][1]) >> 6;
            v = std::max(-32768, std::min(32767, v));
            c = a;
            a = v;
            w.s.push_back((int16_t)v);
        }
        if (fl & 1) {
            if (!(fl & 2))
                w.loop = -1;
            else if (w.loop < 0)
                w.loop = 0;
            break;
        }
        if (o + 32 > size)
            w.loop = -1;
    }
    if (b[0x8a] == 1 && w.loop < 0)
        w.loop = 0; // marked as a looping sound
    if (!w.s.empty())
        waves[id] = std::move(w);
}
void Sound::play(int id, int vol, int tone, int times, int gapMs) {
    std::lock_guard<std::mutex> g(lock);
    auto i = waves.find(id);
    if (i == waves.end())
        return;
    Voice *v = nullptr;
    if (i->second.loop >= 0)
        for (auto &x : voice)
            if (x.id == id && x.w) {
                x.vol = vol / 127.f;
                return;
            } // a loop that is already playing goes on
    if (!v)
        for (auto &x : voice)
            if (!x.w) {
                v = &x;
                break;
            }
    if (!v)
        v = &voice[0];
    v->id = id;
    v->w = &i->second;
    v->pos = 0;
    v->vol = vol / 127.f;
    v->rate = pow(2.0, tone / 12.0);
    v->wait = 0;
    v->gap = (int)(gapMs * 44.1);
    v->again = i->second.loop >= 0 ? 0 : std::max(1, std::min(times, 5)) - 1;
}
static Sound::Voice *rest(Sound::Voice *b, Sound::Voice &v) {
    for (int i = 0; i < 24; i++)
        if (!b[i].w) {
            b[i] = v;
            b[i].pos = 0;
            b[i].wait = v.gap;
            b[i].again = v.again - 1;
            v.again = 0;
            return &b[i];
        }
    return nullptr;
}
void Sound::stop(int id) {
    std::lock_guard<std::mutex> g(lock);
    for (auto &x : voice)
        if (x.id == id) {
            x.w = nullptr;
            x.id = -1;
        }
}
void Sound::volume(int id, int vol) {
    std::lock_guard<std::mutex> g(lock);
    for (auto &x : voice)
        if (x.id == id)
            x.vol = vol / 127.f;
}
struct Sound::Music {
    Bytes d;
    size_t data = 0, end = 0, pos = 0;
    int ch = 2, align = 0, skip = 0;
    int64_t made = 0, loopA = -1, loopB = -1;
    bool plus = true, bad = false, done = false;
    ATRAC3PContext *p = nullptr;
    ATRAC3Context *a = nullptr;
    std::vector<float> L, R;
    size_t at = 0;
    std::vector<float> bl, br;
    int per = 2048;
    bool open(const Bytes &b) {
        d = b;
        if (d.size() < 64 || memcmp(&d[0], "RIFF", 4))
            return false;
        const uint8_t *fmt = nullptr;
        size_t fs = 0;
        int64_t total = 0, off = 0;
        for (size_t i = 12; i + 8 <= d.size();) {
            uint32_t s = rd32(&d[i + 4]);
            const uint8_t *q = &d[i + 8];
            if (i + 8 + (uint64_t)s > d.size())
                s = (uint32_t)(d.size() - i - 8);
            if (!memcmp(&d[i], "fmt ", 4) && s >= 16) {
                fmt = q;
                fs = s;
            } else if (!memcmp(&d[i], "fact", 4) && s >= 4) {
                total = rd32(q);
                if (s >= 12)
                    off = rd32(q + 8);
                else if (s >= 8)
                    off = rd32(q + 4);
            } else if (!memcmp(&d[i], "smpl", 4) && s >= 60 && rd32(q + 28) > 0) {
                loopA = rd32(q + 44);
                loopB = (int64_t)rd32(q + 48) + 1;
            } else if (!memcmp(&d[i], "data", 4)) {
                data = i + 8;
                end = data + s;
                break;
            }
            i += 8 + s + (s & 1);
        }
        if (!fmt || !data)
            return false;
        ch = rd16(fmt + 2);
        align = rd16(fmt + 12);
        plus = rd16(fmt) == 0xfffe;
        if (plus)
            p = atrac3p_alloc(ch, &align);
        else {
            per = 1024;
            a = atrac3_alloc(ch, &align, fmt + 18, (int)(fs > 18 ? fs - 18 : 0));
        }
        if ((!p && !a) || align <= 0)
            return false;
        pos = data;
        int delay = plus ? 368 : 69;
        skip = (int)off + delay;
        stop = total ? total + 0 : 0;
        if (loopA >= 0) {
            loopA -= off;
            loopB -= off;
            if (loopA < 0)
                loopA = 0;
        }
        bl.resize(per * 2 + 64);
        br.resize(per * 2 + 64);
        return true;
    }
    int64_t stop = 0;
    bool more() {
        L.clear();
        R.clear();
        at = 0;
        if (pos + align > end)
            return false;
        float *o[2] = {bl.data(), br.data()};
        int n = 0;
        int r = plus ? atrac3p_decode_frame(p, o, &n, &d[pos], align) : atrac3_decode_frame(a, o, &n, &d[pos], align);
        pos += align;
        if (r < 0)
            n = per;
        if (r < 0) {
            std::fill(bl.begin(), bl.end(), 0.f);
            std::fill(br.begin(), br.end(), 0.f);
        }
        int s = 0;
        if (skip > 0) {
            s = std::min(skip, n);
            skip -= s;
        }
        for (int i = s; i < n; i++) {
            L.push_back(bl[i]);
            R.push_back(ch > 1 ? br[i] : bl[i]);
        }
        return true;
    }
    void rewind(int64_t to) {
        int fr = (int)((to + skip0) / per);
        int back = std::min(fr, 2);
        pos = data + (size_t)(fr - back) * align;
        skip = (int)(to + skip0 - (int64_t)(fr - back) * per);
        made = to;
        if (plus)
            atrac3p_flush_buffers(p);
        else
            atrac3_flush_buffers(a);
        L.clear();
        R.clear();
        at = 0;
    }
    int64_t skip0 = 0;
    bool next(float &l, float &r) {
        int guard = 0;
        for (;;) {
            int64_t e = loopB > 0 ? loopB : stop;
            if (e && made >= e)
                rewind(loopA >= 0 ? loopA : 0);
            if (at < L.size())
                break;
            if (!more()) {
                if (++guard > 3)
                    return false;
                rewind(loopA >= 0 ? loopA : 0);
            } else if (++guard > 16)
                return false;
        }
        l = L[at];
        r = R[at];
        at++;
        made++;
        return true;
    }
    ~Music() {
        if (p)
            atrac3p_free(p);
        if (a)
            atrac3_free(a);
    }
};
void Sound::bgm(const Bytes &b, int id, int vol, int outMs, int ms) {
    Music *m = new Music;
    if (!m->open(b)) {
        delete m;
        return;
    }
    m->skip0 = m->skip;
    std::lock_guard<std::mutex> g(lock);
    delete old;
    old = cur;
    oldGain = curGain;
    oldStep = 1.f / (44.1f * std::max(outMs, 30));
    cur = m;
    curGain = ms ? 0 : 1;
    curStep = ms ? 1.f / (44.1f * ms) : 0;
    bgmId = id;
    bgmVol = vol;
    if (!old)
        volNow = vol / 127.f;
}
void Sound::bgmStop(int ms) {
    std::lock_guard<std::mutex> g(lock);
    if (!cur)
        return;
    delete old;
    old = cur;
    cur = nullptr;
    oldGain = curGain;
    oldStep = 1.f / (44.1f * std::max(ms, 30));
    bgmId = -1;
}
void Sound::bgmVolume(int v) {
    std::lock_guard<std::mutex> g(lock);
    bgmVol = v;
}
void Sound::stopAll() {
    bgmStop(100);
    std::lock_guard<std::mutex> g(lock);
    for (auto &x : voice) {
        x.w = nullptr;
        x.id = -1;
    }
}
void Sound::mix(float *o, int n) {
    std::lock_guard<std::mutex> g(lock);
    for (int i = 0; i < n; i++) {
        float L = 0, R = 0, l, r;
        volNow += (bgmVol / 127.f - volNow) * 0.0005f;
        if (cur) {
            curGain = std::min(1.f, curGain + curStep);
            if (cur->next(l, r)) {
                L += l * curGain * volNow * music;
                R += r * curGain * volNow * music;
            }
        }
        if (old) {
            oldGain -= oldStep;
            if (oldGain <= 0 || !old->next(l, r)) {
                delete old;
                old = nullptr;
            } else {
                L += l * oldGain * volNow * music;
                R += r * oldGain * volNow * music;
            }
        }
        for (auto &v : voice)
            if (v.w) {
                if (v.wait > 0) {
                    v.wait--;
                    continue;
                }
                if (v.again > 0 && v.pos == 0)
                    rest(voice, v);
                auto &s = v.w->s;
                size_t a = (size_t)v.pos;
                if (a >= s.size()) {
                    if (v.w->loop >= 0) {
                        v.pos = v.w->loop + (v.pos - s.size());
                        a = (size_t)v.pos;
                    } else {
                        v.w = nullptr;
                        v.id = -1;
                        continue;
                    }
                }
                float f = (float)(v.pos - a), x = s[a],
                      y = a + 1 < s.size() ? s[a + 1]
                          : v.w->loop >= 0 ? s[v.w->loop]
                                           : 0;
                x = (x + (y - x) * f) / 32768.f * v.vol * effects;
                L += x;
                R += x;
                v.pos += v.w->rate * v.rate / 44100.0;
            }
        if (filmOn && filmAt < filmL.size()) {
            L += filmL[filmAt] * music;
            R += filmR[filmAt] * music;
            filmAt++;
            filmDone++;
        }
        L *= master * 0.8f;
        R *= master * 0.8f;
        o[2 * i] = std::max(-1.f, std::min(1.f, L));
        o[2 * i + 1] = std::max(-1.f, std::min(1.f, R));
    }
}
Sound::~Sound() {
    delete cur;
    delete old;
}
std::vector<std::pair<int, int>> Sound::loops() {
    std::lock_guard<std::mutex> g(lock);
    std::vector<std::pair<int, int>> v;
    for (auto &x : voice)
        if (x.w && x.w->loop >= 0)
            v.push_back({x.id, (int)(x.vol * 127 + .5f)});
    return v;
}
void Sound::filmStart() {
    std::lock_guard<std::mutex> g(lock);
    filmL.clear();
    filmR.clear();
    filmAt = 0;
    filmDone = 0;
    filmOn = true;
}
void Sound::filmStop() {
    std::lock_guard<std::mutex> g(lock);
    filmL.clear();
    filmR.clear();
    filmAt = 0;
    filmOn = false;
}
void Sound::film(const float *l, const float *r, int n) {
    std::lock_guard<std::mutex> g(lock);
    if (filmAt > 1 << 16) {
        filmL.erase(filmL.begin(), filmL.begin() + filmAt);
        filmR.erase(filmR.begin(), filmR.begin() + filmAt);
        filmAt = 0;
    }
    filmL.insert(filmL.end(), l, l + n);
    filmR.insert(filmR.end(), r, r + n);
}
double Sound::filmTime() {
    std::lock_guard<std::mutex> g(lock);
    return filmDone / 44100.;
}
int Sound::filmLeft() {
    std::lock_guard<std::mutex> g(lock);
    return (int)(filmL.size() - filmAt);
}
