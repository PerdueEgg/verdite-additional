#include "movie.h"
#include "at3/at3_decoders.h"
#include "h264/codec_api.h"
#include <cstring>
#include <algorithm>
extern "C" long WelsCreateDecoder(ISVCDecoder **);
extern "C" void WelsDestroyDecoder(ISVCDecoder *);
bool Movie::open(Disc &d, const std::string &n, Sound &s) {
    close();
    disc = &d;
    snd = &s;
    file = n;
    auto i = d.files.find(n);
    if (i == d.files.end())
        return false;
    size = i->second.size;
    Bytes h;
    if (size < 0x1000 || !d.part(n, 0, 16, h) || memcmp(h.data(), "PSMF", 4))
        return false;
    at = (uint64_t)h[8] << 24 | h[9] << 16 | h[10] << 8 | h[11];
    if (at < 0x100 || at >= size)
        return false;
    if (WelsCreateDecoder(&dec) || !dec) {
        dec = nullptr;
        return false;
    }
    SDecodingParam p;
    memset(&p, 0, sizeof p);
    p.uiTargetDqLayer = 255;
    p.eEcActiveIdc = ERROR_CON_SLICE_COPY;
    p.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
    int q = WELS_LOG_QUIET;
    dec->SetOption(DECODER_OPTION_TRACE_LEVEL, &q);
    if (dec->Initialize(&p)) {
        close();
        return false;
    }
    buf.clear();
    video.clear();
    audio.clear();
    pos = vpos = apos = 0;
    shown = got = 0;
    t = 0;
    over = false;
    ready.clear();
    skip = 368 + 2048;
    align = 0;
    bl.assign(4200, 0);
    br = bl;
    show(std::vector<uint32_t>(480 * 272, 0xff000000));
    snd->filmStart();
    return true;
}
void Movie::close() {
    if (dec) {
        dec->Uninitialize();
        WelsDestroyDecoder(dec);
        dec = nullptr;
    }
    if (a3) {
        atrac3p_free(a3);
        a3 = nullptr;
    }
    if (snd)
        snd->filmStop();
}
bool Movie::demux() { // one more piece of the file
    for (;;) {
        if (buf.size() - pos < 70000 && at < size) {
            buf.erase(buf.begin(), buf.begin() + pos);
            pos = 0;
            size_t n = (size_t)std::min<uint64_t>(1 << 20, size - at);
            Bytes b;
            if (!disc->part(file, at, n, b)) {
                at = size;
            } else {
                at += n;
                buf.insert(buf.end(), b.begin(), b.end());
            }
        }
        while (pos + 4 <= buf.size() && (buf[pos] || buf[pos + 1] || buf[pos + 2] != 1))
            pos++;
        if (pos + 16 > buf.size())
            return false;
        int s = buf[pos + 3];
        if (s == 0xba) {
            pos += 14 + (buf[pos + 13] & 7);
            continue;
        }
        if (s == 0xb9)
            return false;
        size_t l = buf[pos + 4] << 8 | buf[pos + 5], p = pos;
        if (p + 6 + l > buf.size()) {
            pos = buf.size();
            return false;
        }
        pos += 6 + l;
        if ((s == 0xe0 || s == 0xbd) && l >= 3) {
            size_t h = 9 + buf[p + 8];
            if (h > 6 + l)
                continue;
            if (s == 0xe0)
                video.insert(video.end(), buf.begin() + p + h, buf.begin() + p + 6 + l);
            else {
                if (h + 4 > 6 + l || buf[p + h] != 0)
                    continue;
                audio.insert(audio.end(), buf.begin() + p + h + 4, buf.begin() + p + 6 + l);
            }
            return true;
        }
    }
}
void Movie::keep(unsigned char **p, int w, int h, int sy, int sc) {
    std::vector<uint32_t> o(480 * 272, 0xff000000);
    for (int y = 0; y < std::min(h, 272); y++)
        for (int x = 0; x < std::min(w, 480); x++) {
            int Y = p[0][y * sy + x], U = p[1][(y / 2) * sc + x / 2] - 128, V = p[2][(y / 2) * sc + x / 2] - 128;
            auto c = [](int v) { return (uint32_t)std::max(0, std::min(255, v)); };
            o[y * 480 + x] = c(Y + ((359 * V + 128) >> 8)) | c(Y - ((88 * U + 183 * V + 128) >> 8)) << 8 |
                             c(Y + ((454 * U + 128) >> 8)) << 16 | 0xff000000;
        }
    ready.push_back(std::move(o));
    got++;
}
bool Movie::picture() { // hands one picture's worth of data (up to the next marker 00 00 01 09) to the decoder
    size_t e = vpos + 4;
    for (;;) {
        bool hit = false;
        for (; e + 4 <= video.size(); e++)
            if (!video[e] && !video[e + 1] && video[e + 2] == 1 && (video[e + 3] & 31) == 9) {
                hit = true;
                break;
            }
        if (hit || over)
            break;
        if (!demux())
            over = true;
    }
    if (over && e + 4 > video.size())
        e = video.size();
    if (e > vpos && video.size() > vpos) {
        while (e > vpos && e < video.size() && !video[e - 1])
            e--;
        unsigned char *p[3] = {};
        SBufferInfo i;
        memset(&i, 0, sizeof i);
        dec->DecodeFrameNoDelay(&video[vpos], (int)(e - vpos), p, &i);
        if (i.iBufferStatus == 1)
            keep(p, i.UsrData.sSystemBuffer.iWidth, i.UsrData.sSystemBuffer.iHeight, i.UsrData.sSystemBuffer.iStride[0],
                 i.UsrData.sSystemBuffer.iStride[1]);
        vpos = e;
        if (vpos > 1 << 20) {
            video.erase(video.begin(), video.begin() + vpos);
            vpos = 0;
        }
        return true;
    }
    return false;
}
void Movie::sound() {
    while (apos + 8 <= audio.size()) {
        const uint8_t *q = &audio[apos];
        if (q[0] != 0x0f || q[1] != 0xd0) {
            apos++;
            continue;
        }
        int c = q[2] << 8 | q[3], n = (c & 0x3ff) * 8 + 8, ch = c >> 10 & 7;
        if (apos + 8 + n > audio.size())
            break;
        if (!a3) {
            align = n;
            a3 = atrac3p_alloc(ch == 1 ? 1 : 2, &align);
            if (!a3)
                return;
        }
        float *o[2] = {bl.data(), br.data()};
        int k = 0;
        if (atrac3p_decode_frame(a3, o, &k, q + 8, n) < 0) {
            k = 2048;
            std::fill(bl.begin(), bl.end(), 0.f);
            br = bl;
        }
        int s = std::min(skip, k);
        skip -= s;
        snd->film(&bl[s], ch == 1 ? &bl[s] : &br[s], k - s);
        apos += 8 + n;
    }
    if (apos > 1 << 18) {
        audio.erase(audio.begin(), audio.begin() + apos);
        apos = 0;
    }
}
bool Movie::step(double dt) {
    if (!dec)
        return false;
    t += dt;
    double a = snd->filmTime();
    if (a > 0 && (a - t > .12 || t - a > .12) && a < t + 2)
        t += (a - t) * .1;
    long want = (long)(t * 30000 / 1001);
    while (got <= want + 3 && picture()) {
    }
    sound();
    while (!over && snd->filmLeft() < 8192) {
        if (!demux())
            over = true;
        sound();
    }
    while (shown <= want && !ready.empty()) {
        show(std::move(ready.front()));
        ready.erase(ready.begin());
        shown++;
    }
    if (ready.empty() && over && shown <= want) {
        close();
        return false;
    }
    return true;
}
