// Runs King's Field Additional without a window: frames, seed, shotEvery, outdir, [start scene]
#include "kf.h"
#include <cstring>
static void ppm(const Player &p, const std::string &n) {
    FILE *f = fopen(n.c_str(), "wb");
    fprintf(f, "P6 480 272 255\n");
    for (uint32_t c : p.out->pixels()) {
        fputc(c & 255, f);
        fputc(c >> 8 & 255, f);
        fputc(c >> 16 & 255, f);
    }
    fclose(f);
}
int main(int c, char **v) {
    Disc d;
    Sound s;
    Keys k;
    std::string e;
    if (!d.open(v[1]) || !find_keys(d, k)) {
        puts("disc");
        return 1;
    }
    KField p;
    p.saveDir = v[5];
    p.clearFile = std::string(v[5]) + "/clear.sav";
    if (!p.start(d, s, k, "/PSP_GAME/USRDIR/GameData/01_UmdTitle/main.dat", e)) {
        puts(e.c_str());
        return 1;
    }
    p.trace = getenv("TRACE") != 0;
    srand(atoi(v[3]));
    long n = atol(v[2]);
    int every = atoi(v[4]);
    if (c > 6)
        p.jumpTo(atoi(v[6]));
    std::vector<float> a(735 * 2);
    FILE *raw = getenv("RAW") ? fopen(getenv("RAW"), "wb") : nullptr;
    int last = -1;
    std::set<int> shot;
    for (long i = 0; i < n; i++) {
        Input in;
        if (i % 8 == 0) {
            auto o = p.choices();
            if (!o.empty())
                in = o[rand() % o.size()];
            else
                in.ok = p.reading() || (p.watching() && !getenv("FILM"));
            if (p.uiMode()) {
                in = Input();
                in.back = true;
            }
        }
        if (getenv("SAVES") && i % 777 == 0 && !p.uiMode() && !p.watching()) {
            Bytes q = p.pack();
            if (!p.unpack(q)) {
                printf("LOAD FAILED %s\n", p.state().c_str());
                return 1;
            }
            Bytes r = p.pack();
            if (r != q) {
                printf("SAVE DIFFERS %zu %zu %s\n", q.size(), r.size(), p.state().c_str());
            }
        }
        if (getenv("OTHER") && i % 400 == 0 && p.idle()) {
            static Disc b;
            static bool o = b.open(getenv("OTHER")), on = false;
            Bytes q = p.pack();
            if (!o || !p.swapDisc(on ? d : b, e)) {
                printf("SWAP FAILED %s %s\n", e.c_str(), p.state().c_str());
                return 1;
            }
            on = !on;
            Bytes r = p.pack();
            static long n = 0, bad = 0;
            n++;
            if (r.size() != q.size())
                bad++;
            if (n % 10 == 0)
                printf("swaps %ld different %ld english %d\n", n, bad, p.english);
        }
        p.step(in);
        bool take =
            every > 0 ? i % every == 0 : every < 0 && p.sceneId() != last && p.idle() && !shot.count(p.sceneId());
        static std::set<std::string> seen;
        static int nb = 0;
        if (getenv("BOXES") && p.boxKey() != "" && nb < 200 &&
            seen.insert(std::to_string(p.sceneId()) + p.boxKey()).second) {
            p.draw();
            char b[90];
            snprintf(b, 90, "/b%03d_s%d.ppm", nb++, p.sceneId());
            ppm(p, v[5] + std::string(b));
        }
        if (take || i % 300 == 0)
            p.draw();
        if (take) {
            last = p.sceneId();
            shot.insert(last);
            char b[90];
            snprintf(b, 90, "/f%06ld_s%d.ppm", i, last);
            ppm(p, v[5] + std::string(b));
        }
        if (raw) {
            s.mix(a.data(), 735);
            std::vector<int16_t> q;
            for (float x : a)
                q.push_back((int16_t)(x * 32767));
            fwrite(q.data(), 2, q.size(), raw);
        } else if (i % 60 == 0)
            s.mix(a.data(), 735);
    }
    puts(p.state().c_str());
    printf("scenes %zu errors %ld %s\n", p.seen.size(), p.errors, p.lastError.c_str());
    for (auto &x : p.skipped)
        printf(" skipped %d x%ld", x.first, x.second);
    puts("");
    for (int x : p.seen)
        printf("%d ", x);
    puts("");
    if (raw)
        fclose(raw);
}
