#include "pictures.h"
#include <cctype>
#include <cstring>
static const size_t MOST = 700u << 20; // bytes of pictures held ready
bool Pictures::save(const Image &m, const std::string &folder, const std::string &name) {
    char n[24];
    snprintf(n, 24, "%016llx", (unsigned long long)picture_number(m));
    std::string p = folder + "/" + name + "_" + n + ".png";
    SDL_PathInfo info;
    if (SDL_GetPathInfo(p.c_str(), &info))
        return true;
    // Invisible points get the color of their neighbors. Otherwise an upscaler mixes their hidden color into the edges.
    std::vector<uint32_t> c = m.px, d;
    bool clear = false;
    for (uint32_t q : c)
        clear = clear || q >> 24 < 255;
    if (clear) {
        std::vector<uint8_t> known(c.size()), next;
        for (size_t i = 0; i < c.size(); i++)
            known[i] = c[i] >> 24 > 0;
        for (int pass = 0; pass < 12; pass++) {
            d = c;
            next = known;
            for (int y = 0; y < m.h; y++)
                for (int x = 0; x < m.w; x++) {
                    size_t i = (size_t)y * m.w + x;
                    if (known[i])
                        continue;
                    int s[3] = {}, k = 0;
                    for (int b = -1; b < 2; b++)
                        for (int a = -1; a < 2; a++) {
                            int X = x + a, Y = y + b;
                            if (X < 0 || Y < 0 || X >= m.w || Y >= m.h || !known[(size_t)Y * m.w + X])
                                continue;
                            uint32_t q = c[(size_t)Y * m.w + X];
                            for (int j = 0; j < 3; j++)
                                s[j] += q >> 8 * j & 255;
                            k++;
                        }
                    if (k) {
                        d[i] = (uint32_t)(s[0] / k | s[1] / k << 8 | s[2] / k << 16);
                        next[i] = 1;
                    }
                }
            c.swap(d);
            known.swap(next);
        }
    }
    SDL_Surface *s = SDL_CreateSurfaceFrom(m.w, m.h, SDL_PIXELFORMAT_ABGR8888, c.data(), m.w * 4);
    if (s && !clear) {
        SDL_Surface *o = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGB24);
        SDL_DestroySurface(s);
        s = o;
    }
    bool ok = s && SDL_SavePNG(s, p.c_str());
    SDL_DestroySurface(s);
    return ok;
}
Pictures::~Pictures() {
    end();
}
void Pictures::end() {
    if (!worker.joinable())
        return;
    {
        std::lock_guard<std::mutex> l(lock);
        stop = true;
    }
    wake.notify_all();
    worker.join();
    stop = false;
}
static uint64_t inName(const char *n) { // 16 hexadecimal digits in a row
    const char *dot = strrchr(n, '.');
    if (!dot || (SDL_strcasecmp(dot, ".png") && SDL_strcasecmp(dot, ".jpg") && SDL_strcasecmp(dot, ".jpeg")))
        return 0;
    for (const char *p = n; p < dot;) {
        int k = 0;
        while (p + k < dot && isxdigit((unsigned char)p[k]))
            k++;
        if (k == 16)
            return strtoull(std::string(p, 16).c_str(), nullptr, 16);
        p += k + 1;
    }
    return 0;
}
struct Search {
    std::map<uint64_t, std::string> *files;
    int depth;
};
static SDL_EnumerationResult SDLCALL found(void *u, const char *dir, const char *name) {
    Search *s = (Search *)u;
    std::string p = std::string(dir) + name;
    SDL_PathInfo i;
    if (!SDL_GetPathInfo(p.c_str(), &i))
        return SDL_ENUM_CONTINUE;
    if (i.type == SDL_PATHTYPE_FILE) {
        if (uint64_t n = inName(name))
            (*s->files)[n] = p;
    } else if (i.type == SDL_PATHTYPE_DIRECTORY && s->depth > 0) {
        s->depth--;
        SDL_EnumerateDirectory((p + "/").c_str(), found, s);
        s->depth++;
    }
    return SDL_ENUM_CONTINUE;
}
int Pictures::scan(const std::string &folder) {
    end();
    files.clear();
    kept.clear();
    todo.clear();
    busy.clear();
    bytes = 0;
    Search s{&files, 4};
    SDL_EnumerateDirectory((folder + "/").c_str(), found, &s);
    if (!files.empty())
        worker = std::thread([this] { work(); });
    return count();
}
ImagePtr Pictures::read(const std::string &path) {
    Bytes b;
    if (FILE *f = open_utf8(path)) {
        uint8_t t[65536];
        size_t n;
        while ((n = fread(t, 1, sizeof t, f)))
            b.insert(b.end(), t, t + n);
        fclose(f);
    }
    auto m = std::make_shared<Image>();
    if (b.empty() || !jpg_decode(b.data(), b.size(), *m) || m->w > 16384 || m->h > 16384)
        return nullptr;
    return m;
}
void Pictures::keep(uint64_t n, ImagePtr im) { // with the lock held
    if (im)
        bytes += im->px.size() * 4;
    kept[n] = {im, ++clock};
    while (bytes > MOST && kept.size() > 1) {
        auto o = kept.end();
        for (auto i = kept.begin(); i != kept.end(); ++i)
            if (i->second.im && i->first != n && (o == kept.end() || i->second.used < o->second.used))
                o = i;
        if (o == kept.end())
            break;
        bytes -= o->second.im->px.size() * 4;
        kept.erase(o);
    }
}
void Pictures::work() {
    std::unique_lock<std::mutex> l(lock);
    while (true) {
        wake.wait(l, [&] { return stop || !todo.empty(); });
        if (stop)
            return;
        uint64_t n = todo.front();
        todo.erase(todo.begin());
        if (kept.count(n) || busy.count(n))
            continue;
        busy.insert(n);
        std::string p = files[n];
        l.unlock();
        ImagePtr im = read(p);
        l.lock();
        busy.erase(n);
        keep(n, im);
        ready.notify_all();
    }
}
void Pictures::ahead(const Image &m) {
    if (files.empty() || !m.picture)
        return;
    uint64_t n = picture_number(m);
    if (!files.count(n))
        return;
    std::lock_guard<std::mutex> l(lock);
    auto i = kept.find(n);
    if (i != kept.end())
        i->second.used = ++clock;
    else {
        todo.push_back(n);
        wake.notify_one();
    }
}
ImagePtr Pictures::get(const Image &m) {
    if (files.empty() || !m.picture)
        return nullptr;
    uint64_t n = picture_number(m);
    auto f = files.find(n);
    if (f == files.end())
        return nullptr;
    std::unique_lock<std::mutex> l(lock);
    ready.wait(l, [&] { return !busy.count(n); });
    auto i = kept.find(n);
    if (i == kept.end()) {
        busy.insert(n);
        l.unlock();
        ImagePtr im = read(f->second);
        l.lock();
        busy.erase(n);
        keep(n, im);
        i = kept.find(n);
    }
    i->second.used = ++clock;
    return i->second.im;
}
