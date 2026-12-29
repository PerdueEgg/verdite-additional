#include "player.h"
#include <cstring>
#include <cmath>
#include <algorithm>
#include <ctime>
static std::string now();
static bool lead(unsigned char c) {
    return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc);
}
// ---------------------------------------------------------------- start
bool Player::start(Disc &d, Sound &s, const Keys &k, const std::string &game, std::string &err) {
    disc = &d;
    snd = &s;
    Bytes b;
    if (!d.read(game, b)) {
        err = "game not found on the disc";
        return false;
    }
    if (!g.load(k, b, err))
        return false;
    {
        std::lock_guard<std::mutex> l(s.lock);
        s.waves.clear();
    }
    for (auto &x : g.se)
        s.add(x.first, x.second);
    if (!loadSkin(d, 2, err))
        return false;
    original = words();
    english_ = false;
    cv = Shot();
    out = before = plain = finished();
    reset();
    return true;
}
bool Player::loadSkin(Disc &d, int fid, std::string &err) {
    Bytes sys, lay, gim;
    if (!d.read("/PSP_GAME/USRDIR/Bnd/AdvSys.bnd", sys) || !bnd_get(sys, "Layout.lmn", lay) ||
        !bnd_get(sys, "sk_sys.gim", gim)) {
        err = "AdvSys.bnd is missing";
        return false;
    }
    gim_decode(gim.data(), gim.size(), tex[3]);
    {
        int n = rd16(&lay[8]);
        (void)n;
        uint32_t np = rd32(&lay[0x14]);
        size_t o = 0x20;
        for (uint32_t i = 0; i < np && o + 0x50 <= lay.size(); i++, o += 0x50)
            pos[(const char *)&lay[o]] = {(int16_t)rd16(&lay[o + 64]), (int16_t)rd16(&lay[o + 66]),
                                          (const char *)&lay[o + 32], rd16(&lay[o + 68]), rd16(&lay[o + 70])};
        for (; o + 64 <= lay.size() && lay[o]; o += 64)
            spr[(const char *)&lay[o]] = {(int)rd32(&lay[o + 32]), (int)rd32(&lay[o + 36]), (int)rd32(&lay[o + 40]),
                                          (int)rd32(&lay[o + 44]), (int)rd32(&lay[o + 48])};
    }
    Bytes &sk = g.skin;
    if (sk.empty())
        d.read("/PSP_GAME/USRDIR/Layout/SkinData/0000.SKN", sk);
    {
        int t = 0;
        for (size_t i = 0; i + 16 < sk.size() && t < 3; i += 16)
            if (!memcmp(&sk[i], "MIG.00", 6))
                gim_decode(&sk[i], sk.size() - i, tex[t++]);
    }
    Bytes f, x;
    char fn[80];
    snprintf(fn, 80, "/PSP_GAME/USRDIR/Font/BitFont_Game%02d.bnd", fid);
    if (!d.read(fn, f)) {
        err = "font is missing";
        return false;
    }
    bnd_get(f, "Ccm.ccm", ccm);
    for (int i = 0; i < 2; i++) {
        char n[16];
        snprintf(n, 16, "Tex0%d.gim", i);
        if (!bnd_get(f, n, x) || !gim_decode(x.data(), x.size(), fontTex[i], &fontIx[i])) {
            err = "font is damaged";
            return false;
        }
    }
    if (bnd_get(f, "Plt00.plt", x)) {
        plt.resize(x.size() / 4);
        for (size_t i = 0; i < plt.size(); i++)
            plt[i] = rd32(&x[4 * i]);
    }
    shapes.clear();
    for (int c = 33; c < 127; c++) { // how wide each letter really is
        int l = 16, r = -1;
        if (ImagePtr m = shape(c))
            for (int y = 0; y < m->h; y++)
                for (int x = 0; x < std::min(16, m->w); x++)
                    if ((int)((m->at(x, y) >> 24) / 255.f * 256) * 255 >> 8 > 100) {
                        l = std::min(l, x);
                        r = std::max(r, x);
                    }
        inkL[c] = (int8_t)(r < 0 ? 0 : l);
        inkW[c] = (int8_t)(r < 0 ? 0 : r - l + 1);
    }
    Bytes ic;
    if (d.read("/PSP_GAME/USRDIR/Layout/Cursor/icon_01.icn", ic) && ic.size() > 0x80)
        gim_decode(&ic[0x80], ic.size() - 0x80, icon);
    return true;
}
void Player::reset() {
    vars.clear();
    for (auto &i : g.items)
        vars.push_back(i.init);
    stack.clear();
    queue.clear();
    gone.clear();
    local.clear();
    memset(tmp, 0, sizeof tmp);
    block = NONE;
    has[0] = has[1] = false;
    pending = -1;
    pendItem = -1;
    itemList = false;
    tab = row = top = 0;
    folder = -1;
    run = Run();
    veil = 0;
    scene = -1;
    saveUi = 0;
    before = std::make_shared<Shot>();
    fx = 0;
    if (snd)
        snd->stopAll();
    enter(g.start, true);
}
// ---------------------------------------------------------------- variables and scripts
int Player::get(int v) const {
    if (v >= 0 && v < (int)vars.size())
        return vars[v];
    if (v >= 4000 && v < 4256)
        return tmp[v - 4000];
    return 0;
}
void Player::set(int v, int x) {
    if (v >= 0 && v < (int)vars.size())
        vars[v] = std::max(-32768, std::min(32767, x));
    else if (v >= 4000 && v < 4256)
        tmp[v - 4000] = x;
}
int Player::val(const uint8_t *p) const {
    return rd16(p) ? get(rd16(p + 2)) : (int16_t)rd16(p + 2);
}
const Event *Player::event(const Run &r) const {
    if (r.ev < 0)
        return nullptr;
    const auto &e = r.global ? g.events : g.scenes[scene].events;
    return r.ev < (int)e.size() ? &e[r.ev] : nullptr;
}
// ---------------------------------------------------------------- languages
Player::Words Player::words() const {
    Words w;
    w.texts = g.texts;
    for (auto &c : g.cmds)
        w.cmds.push_back(c.name);
    for (auto &c : g.items)
        w.items.push_back(c.name);
    for (auto &c : g.folders)
        w.folders.push_back(c.name);
    w.tabs[0] = g.tabGlobal;
    w.tabs[1] = g.tabLocal;
    w.tabs[2] = g.itemTab;
    for (auto &c : g.scenes) {
        w.sceneTexts.push_back(c.texts);
        w.sceneCmds.push_back({});
        for (auto &d : c.cmds)
            w.sceneCmds.back().push_back(d.name);
    }
    return w;
}
void Player::setWords(const Words &w) {
    g.texts = w.texts;
    for (size_t i = 0; i < g.cmds.size(); i++)
        g.cmds[i].name = w.cmds[i];
    for (size_t i = 0; i < g.items.size(); i++)
        g.items[i].name = w.items[i];
    for (size_t i = 0; i < g.folders.size(); i++)
        g.folders[i].name = w.folders[i];
    g.tabGlobal = w.tabs[0];
    g.tabLocal = w.tabs[1];
    g.itemTab = w.tabs[2];
    for (size_t i = 0; i < g.scenes.size(); i++) {
        g.scenes[i].texts = w.sceneTexts[i];
        for (size_t j = 0; j < g.scenes[i].cmds.size(); j++)
            g.scenes[i].cmds[j].name = w.sceneCmds[i][j];
    }
}
static std::string bare(const std::string &s) { // without colors, spaces and line ends
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '#' && i + 1 < s.size() && s[i + 1] != '#') {
            i++;
            if (i + 1 < s.size() && s[i + 1] == '[')
                i = std::min(s.find(']', i), s.size());
        } else if (s.compare(i, 2, "\x81\x40") == 0)
            i++;
        else if (s.compare(i, 2, "\x81\x69") == 0)
            o += '(', i++;
        else if (s.compare(i, 2, "\x81\x6a") == 0)
            o += ')', i++;
        else if (lead(s[i])) {
            o += s.substr(i, 2);
            i++;
        } else if (s[i] != ' ' && s[i] != '\n' && s[i] != '\r')
            o += s[i];
    }
    return o;
}
// The workbook holds plain text; its place in the window, colors and bold come from the original.
static std::string dress(const std::string &jp, std::string en) {
    if (bare(jp) == bare(en))
        return jp;
    std::string o;
    size_t i = 0;
    for (;; i++) {
        if (i < jp.size() && (jp[i] == '\n' || jp[i] == '\r'))
            o += jp[i];
        else if (jp.compare(i, 2, "\x81\x40") == 0)
            o += jp.substr(i++, 2);
        else if (jp.compare(i, 3, "#d[") == 0 && jp.find(']', i) != std::string::npos) {
            size_t e = jp.find(']', i);
            o += jp.substr(i, e + 1 - i);
            i = e;
        } else
            break;
    }
    std::string rest = jp.substr(std::min(i, jp.size()));
    size_t l0 = o.rfind('\n') + 1; // every line begins as far in as the first
    if (o.compare(l0, 2, "\x81\x40") == 0)
        for (size_t n = en.find('\n'); n != std::string::npos; n = en.find('\n', n + 1))
            en.insert(n + 1, o.substr(l0));
    while (!rest.empty() && (rest.back() == '\n' || rest.back() == '\r'))
        rest.pop_back();
    if (rest.compare(0, 2, "#b") == 0) {
        size_t e = rest.find("#b", 2), l = e + 2 == rest.size() ? std::string::npos : en.find('\n');
        return o + "#b" + en.substr(0, l) + "#b" + (l == std::string::npos ? "" : en.substr(l));
    }
    size_t c = rest.find("#c[");
    if (c == std::string::npos)
        return o + en;
    std::string color = rest.substr(c, rest.find(']', c) + 1 - c);
    if (c == 0 && rest.find("#c", 3) + 2 == rest.size())
        return o + color + en + "#c";
    size_t a = en.find('"'), b = a == std::string::npos ? a : en.find('"', a + 1);
    if (b == std::string::npos)
        return o + en;
    return o + en.substr(0, a) + color + en.substr(a, b + 1 - a) + "#c" + en.substr(b + 1);
}
void Player::setEnglish(const Translation *t) {
    Words w = original;
    english_ = t != nullptr;
    places.clear();
    if (t) {
        for (auto &i : t->text)
            if (!i.first.compare(0, 4, "map/"))
                places[atoi(i.first.c_str() + 4)] = i.second;
        auto put = [&](std::string &s, const char *form, int a, int b) {
            char k[40];
            snprintf(k, 40, form, a, b);
            auto i = t->text.find(k);
            if (i != t->text.end() && !i->second.empty())
                s = dress(s, i->second);
        };
        for (size_t i = 0; i < w.texts.size(); i++)
            put(w.texts[i], "common#%03d", (int)i, 0);
        for (size_t i = 0; i < w.cmds.size(); i++)
            put(w.cmds[i], "command#%02d", g.cmds[i].id, 0);
        for (size_t i = 0; i < w.items.size(); i++)
            put(w.items[i], "item#%03d", (int)i, 0);
        for (size_t i = 0; i < w.texts.size(); i++) // a text that is just the name of an item
            for (size_t j = 0; j < w.items.size() && w.texts[i] == original.texts[i]; j++)
                if (w.texts[i] == original.items[j] && w.items[j] != original.items[j])
                    w.texts[i] = w.items[j];
        for (size_t i = 0; i < w.folders.size(); i++)
            put(w.folders[i], "folder#%d", (int)i, 0);
        for (int i = 0; i < 3; i++)
            put(w.tabs[i], "tab#%d", i, 0);
        std::map<std::string, std::string> names; // one name stands in many scenes, and once in the workbook
        for (size_t i = 0; i < w.sceneCmds.size(); i++)
            for (size_t j = 0; j < w.sceneCmds[i].size(); j++) {
                std::string n = w.sceneCmds[i][j], e = n;
                put(e, "name/%03d#%02d", (int)i, (int)j);
                if (e != n)
                    names[n] = e;
            }
        for (size_t i = 0; i < w.sceneTexts.size(); i++) {
            for (size_t j = 0; j < w.sceneTexts[i].size(); j++) {
                std::string &s = w.sceneTexts[i][j], was = s;
                put(s, "scene/%03d#%03d", (int)i, (int)j);
                int dots = 0; // the list of names stays as it is
                for (size_t k = 0; s == was && (k = s.find("\x81\x45", k)) != std::string::npos; k += 2)
                    dots++;
                if (dots > 4)
                    s = "\x01" + s;
            }
            for (auto &n : w.sceneCmds[i])
                if (names.count(n))
                    n = names[n];
        }
    }
    setWords(w);
    for (int i = 0; i < 2; i++)
        if (has[i]) {
            shown[i].s = wrapText(text(shown[i].id), shown[i].cols);
            if (shown[i].stage)
                shown[i].pos = 1e9f;
        }
    if (block == DIALOG) {
        askTexts();
        place();
    }
}
std::string Player::spot(int r) const {
    if (r >= 0)
        for (auto &e : g.scenes[scene].events)
            if (e.flags & 4 && e.mask[r >> 3] >> (7 - (r & 7)) & 1)
                for (int i = 0; i + 1 < e.s.n; i++) {
                    const uint8_t *p = e.s.code + 16 * i;
                    auto f = rd32(p) == 0x0a ? places.find((int)rd32(p + 4)) : places.end();
                    if (f != places.end())
                        return f->second;
                }
    return "";
}
void Player::askTexts() {
    ask.q.clear();
    ask.a.clear();
    if (!(ask.w >> 29 & 1))
        ask.q = wrapText(text(ask.w >> 12 & 0xfff), 18);
    int n = ask.w >> 24 & 7;
    for (int i = 0; i < n && i < 5; i++)
        ask.a.push_back(text(i == 2 ? (int)(ask.t >> 24 & 0xff) << 4 | (int)(ask.t >> 32 & 15) // split over two words
                                    : (int)(ask.t >> (12 * i) & 0xfff)));
}
std::string Player::text(int id) const {
    const auto &s = g.scenes[scene].texts;
    if (id >= 3000)
        return id - 3000 < (int)s.size() ? s[id - 3000] : "";
    return id < (int)g.texts.size() ? g.texts[id] : "";
}
void Player::enter(int s, bool ev) {
    if (s < 0 || s >= (int)g.scenes.size() || g.scenes[s].rows == 0) {
        errors++;
        lastError = "no scene " + std::to_string(s);
        return;
    }
    scene = s;
    seen.insert(s);
    has[0] = false;
    pending = -1;
    pendItem = -1;
    itemList = false;
    run = Run();
    if (!ev)
        return;
    queue.clear();
    local.clear();
    for (size_t i = 0; i < g.scenes[s].cmds.size(); i++)
        local.push_back(3000 + (int)i);
    tab = 0;
    row = top = 0;
    folder = -1;
    for (size_t i = 0; i < g.events.size(); i++)
        if (g.events[i].flags == 2)
            queue.push_back({(int)i, true, 0});
    for (size_t i = 0; i < g.scenes[s].events.size(); i++)
        if (g.scenes[s].events[i].flags == 2)
            queue.push_back({(int)i, false, 0});
}
void Player::go(int s, int f, int ms, uint32_t col, bool fresh) {
    remember(out);
    enter(s, fresh);
    veil = veilTo = 0;
    flashes = shake = 0;
    fx = ms > 0 ? f : 0;
    fxT = 0;
    fxMs = ms;
    fxCol = col;
    if (fx)
        block = MOVE;
}
void Player::music(int id, int v, int outMs, int inMs) {
    char n[80];
    snprintf(n, 80, "/PSP_GAME/USRDIR/sound/BGM/bgm%05d.at3", id);
    Bytes b;
    if (disc->read(n, b))
        snd->bgm(b, id, v, outMs, inMs);
    else {
        errors++;
        lastError = n;
    }
}
bool Player::exec() {
    const Event *e = event(run);
    if (!e || run.pc < 0 || run.pc >= e->s.n) {
        run = Run();
        return true;
    }
    const uint8_t *p = e->s.code + (size_t)run.pc * 16;
    int op = (int)rd32(p);
    run.pc++;
    if (op == 0x5c) {
        run = Run();
        return true;
    }
    auto F = [&](int a, int b) -> int {
        switch (op) {
            case 0x3c:
                return a + b;
            case 0x3d:
                return a - b;
            case 0x3e:
                return a * b;
            case 0x3f:
                return b ? a / b : 0;
            case 0x40:
                return b ? a % b : 0;
            case 0x41:
                return a & b;
            case 0x42:
                return a | b;
            case 0x43:
                return a ^ b;
            case 0x45:
                return a == b;
            case 0x46:
                return a != b;
            case 0x47:
                return a < b;
            case 0x48:
                return a > b;
            case 0x49:
                return a <= b;
            case 0x4a:
                return a >= b;
        }
        return 0;
    };
    switch (op) {
        case 0x1e:
            set(rd16(p + 4), val(p + 8));
            break;
        case 0x44:
            set(rd16(p + 4), !val(p + 8));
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
        case 0x4a:
            set(rd16(p + 4), F(val(p + 8), val(p + 12)));
            break;
        case 0x4b: {
            int lo = val(p + 8), hi = val(p + 12);
            set(rd16(p + 4), lo + (hi > 0 ? rand() % hi : 0));
            break;
        }
        case 0x5a:
            run.pc = (int)rd32(p + 4);
            break;
        case 0x5b:
            run.pc = (int)(get(rd16(p + 4)) ? rd32(p + 8) : rd32(p + 12));
            break;
        case 0x5d:
            block = WAITING;
            timer = rd32(p + 4) / 1000.0;
            return false;
        case 0x0a:
        case 0x0b: {
            int s = (int)rd32(p + 4), f = rd16(p + 8), ms = rd16(p + 10);
            uint32_t c = rd32(p + 12);
            if (op == 0x0b) {
                if (stack.size() >= 16)
                    stack.erase(stack.begin());
                stack.push_back({scene, run, queue, local});
            }
            go(s, f & 15, ms, c, true);
            return false;
        }
        case 0x0c: {
            int f = rd16(p + 4), ms = rd16(p + 6);
            uint32_t c = rd32(p + 8);
            if (stack.empty()) {
                errors++;
                lastError = "return without a call in scene " + std::to_string(scene);
                run = Run();
                return true;
            }
            Level l = stack.back();
            stack.pop_back();
            go(l.scene, f & 15, ms, c, false);
            run = l.run;
            queue = l.queue;
            local = l.local;
            return false;
        }
        case 0x28:
        case 0x29: {
            int id = rd16(p + 4), t = op == 0x29;
            Line l;
            l.id = id & 0xfff;
            l.cols = !t && g.scenes[scene].full ? 28 : 18;
            l.s = wrapText(text(l.id), l.cols);
            l.target = t;
            l.attr = (int)rd32(p + 8);
            l.wait = id & 0x1000;
            l.skip = id & 0x4000;
            l.ms = rd16(p + 6);
            l.speed = id & 0x2000 ? rdf(p + 12) : l.attr == 3 ? 0.01f : 0.25f;
            if (l.speed <= 0)
                l.speed = 0.25f;
            if (l.attr == 1)
                l.pos = 1e9f;
            if (l.attr == 3) {
                l.alpha = 0;
                l.pos = 1e9f;
            }
            shown[t] = l;
            has[t] = true;
            active = t;
            block = TEXT;
            return false;
        }
        case 0x2a:
            has[rd32(p + 4) ? 1 : 0] = false;
            break;
        case 0x32: {
            int c = rd16(p + 4);
            if (c >= 3000) {
                if (std::find(local.begin(), local.end(), c) == local.end())
                    local.push_back(c);
            } else
                gone.erase(c);
            break;
        }
        case 0x33: {
            int c = rd16(p + 4);
            if (c >= 3000)
                local.erase(std::remove(local.begin(), local.end(), c), local.end());
            else
                gone.insert(c);
            break;
        }
        case 0x64: {
            uint32_t w = rd32(p + 4);
            uint64_t t = rd32(p + 8) | (uint64_t)rd32(p + 12) << 32;
            ask = Ask();
            ask.var = w & 0xfff;
            ask.w = w;
            ask.t = t;
            askTexts();
            ask.pos = (int)(t >> 60);
            ask.frame = !(w >> 30 & 1);
            ask.cancel = w >> 31;
            ask.back = !(w >> 28 & 1);
            ask.sel = 0;
            place();
            block = DIALOG;
            return false;
        }
        case 0x6e:
            snd->play(rd16(p + 4), rd16(p + 6), (int16_t)rd16(p + 10), rd16(p + 12), rd16(p + 14));
            break;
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
            break; // reads music ahead; not needed here
        case 0x82:
            reset();
            return false;
        // 8c fade out, 8d fade in, 8e flash, 8f shake. Lowest bit of the last value: wait for the end; next bit: whole
        // screen
        case 0x8c:
        case 0x8d: {
            bool in = op == 0x8d;
            int f = (int)rd32(p + 12);
            veilCol = rd32(p + 8);
            double ms = std::max(1u, rd32(p + 4));
            if (in)
                veil = 1;
            veilTo = in ? 0 : 1;
            veilStep = (float)(1000 / 60.0 / ms);
            veilPic = !(f & 2);
            flashes = 0;
            if (f & 1) {
                block = FADE;
                return false;
            }
            break;
        }
        case 0x8e: {
            int f = (int)rd32(p + 12);
            veilCol = rd32(p + 8);
            double ms = std::max<int>(1, rd16(p + 4));
            flashes = std::max<int>(1, rd16(p + 6));
            veil = 0;
            veilTo = 1;
            veilStep = (float)(1000 / 60.0 / ms);
            veilPic = !(f & 2);
            if (f & 1) {
                block = FADE;
                return false;
            }
            break;
        }
        case 0x8f:
            shakeW = std::max(1, std::min<int>(8, rd16(p + 4)));
            shake = std::max(1, std::min<int>(60, rd16(p + 6))) * 2;
            shakeMs = std::max<int>(16, rd16(p + 8));
            shakeT = 0;
            if (rd32(p + 12) & 1) {
                block = FADE;
                return false;
            }
            break;
        case 0x01:
            saveUi = 1;
            saveSel = 0;
            sure = -1;
            fromMenu = false;
            return false;
        case 0x00:
            saveUi = 2;
            saveSel = 0;
            fromMenu = false;
            return false;
        default:
            unknown++;
            lastError = "command " + std::to_string(op);
            break;
    }
    return true;
}
void Player::place() {
    const Scene &s = g.scenes[scene];
    int cw = s.full ? 480 : 320, ox = s.full ? 0 : 8, ch = s.full ? 272 : 180;
    int w = width(ask.q);
    for (auto &a : ask.a)
        w = std::max(w, width(a) + 16);
    w = (w + 15) / 8 * 8;
    int ql = ask.q.empty() ? 0 : 1 + (int)std::count(ask.q.begin(), ask.q.end(), '\n');
    int h = ql * 18 + (ql && ask.a.size() ? 6 : 0) + (int)ask.a.size() * 18;
    h = (h + 7) / 8 * 8;
    int x = ox + (cw - w) / 2,
        y = ask.pos >= 15 ? ox + (ch - h) / 2 : ox + 12 + ask.pos * std::max(0, ch - h - 24) / 14;
    ask.box = {x, y, w, h};
    ask.rowY = y + ql * 18 + (ql ? 6 : 0);
}
bool Player::fire(int cmd, int region, int item) {
    auto look = [&](const std::vector<Event> &v, bool gl) {
        for (size_t i = 0; i < v.size(); i++) {
            const Event &e = v[i];
            if (e.flags & 3)
                continue;
            bool c = e.flags & 0x10, r = e.flags & 4, t = e.flags & 8;
            if (c ? e.cmd != cmd : cmd >= 0)
                continue;
            if (r && (region < 0 || !(e.mask[region >> 3] >> (7 - (region & 7)) & 1)))
                continue;
            if (t && e.item != item)
                continue;
            if (!r && !c && !t)
                continue;
            run = {(int)i, gl, 0};
            return true;
        }
        return false;
    };
    return look(g.scenes[scene].events, false) || look(g.events, true);
}
// ---------------------------------------------------------------- the player's choices
const Command *Player::command(int id) const {
    if (id >= 3000)
        return id - 3000 < (int)g.scenes[scene].cmds.size() ? &g.scenes[scene].cmds[id - 3000] : nullptr;
    return id >= 0 && id < (int)g.cmds.size() ? &g.cmds[id] : nullptr;
}
std::vector<Player::Entry> Player::list() const {
    std::vector<Entry> v;
    if (tab == 1) {
        for (int c : local)
            if (const Command *k = command(c))
                v.push_back({0, c, k->name});
        return v;
    }
    if (g.folders.empty())
        return v;
    int f = folder < 0 ? 0 : folder;
    for (int i = g.folders[f].first; i >= 0 && i < (int)g.folders.size() && v.size() < 200; i = g.folders[i].next) {
        const Folder &o = g.folders[i];
        if (o.type == 1)
            v.push_back({1, i, o.name});
        else if (!gone.count(o.cmd))
            if (const Command *k = command(o.cmd))
                v.push_back({0, o.cmd, k->name});
    }
    return v;
}
std::vector<int> Player::bag() const {
    std::vector<int> v;
    for (size_t i = 0; i < g.items.size(); i++)
        if (g.items[i].visible && (vars[i] != 0 || g.items[i].zero))
            v.push_back((int)i);
    return v;
}
void Player::sound(int i) {
    if (g.sysSe[i] >= 0)
        snd->play(g.sysSe[i], g.sysVol[i]);
}
void Player::choose(const Entry &e) {
    if (e.kind == 1) {
        folder = e.id;
        row = top = 0;
        sound(5);
        return;
    }
    sound(3);
    const Command *c = command(e.id);
    pending = e.id;
    pendItem = -1;
    if (c->mode == 1 || c->mode == 3) {
        itemList = true;
        itemRow = itemTop = 0;
        focus = 0;
        return;
    }
    if (c->mode == 2) {
        focus = 1;
        return;
    }
    pending = -1;
    if (!fire(e.id, -1, -1) && c->error) {
        Line l;
        l.id = c->error;
        l.s = wrapText(text(l.id), 18);
        l.target = 1;
        l.wait = true;
        l.skip = true;
        shown[1] = l;
        has[1] = true;
        active = 1;
        block = TEXT;
        sound(8);
    }
}
bool Player::valid(int r) const {
    return r >= 0 && !(g.scenes[scene].invalid[r >> 3] >> (7 - (r & 7)) & 1);
}
int Player::regionAt(float x, float y) const {
    const Scene &s = g.scenes[scene];
    int w = s.full ? 480 : 320, h = s.full ? 272 : 180, ox = s.full ? 0 : 8, oy = ox;
    x -= ox;
    y -= oy;
    if (x < 0 || y < 0 || x >= w || y >= h || !s.cols)
        return -1;
    int r = (int)(y * s.rows / h) * s.cols + (int)(x * s.cols / w);
    return r < 400 ? r : -1;
}
void Player::useRegion(int r) {
    if (r < 0)
        return;
    int c = pending, i = pendItem;
    const Command *k = c >= 0 ? command(c) : nullptr;
    pending = -1;
    pendItem = -1;
    if (fire(c, r, i)) {
        sound(0);
        return;
    }
    if (k && k->error) {
        Line l;
        l.id = k->error;
        l.s = wrapText(text(l.id), 18);
        l.target = 1;
        l.wait = true;
        l.skip = true;
        shown[1] = l;
        has[1] = true;
        active = 1;
        block = TEXT;
        sound(8);
    } else if (k)
        pending = c, pendItem = i;
}
bool Player::idle() const {
    return block == NONE && run.ev < 0 && queue.empty() && !saveUi && !fx;
}
void Player::updateText(const Input &in) {
    Line &l = shown[active];
    bool press = in.ok || in.click;
    int n = count(l.s);
    if (l.stage == 0) {
        if (l.attr == 3) {
            l.alpha += l.speed;
            if (press && l.skip)
                l.alpha = 1;
            if (l.alpha >= 1) {
                l.alpha = 1;
                l.stage = 1;
                timer = l.ms / 1000.0;
            }
        } else {
            l.pos += l.speed * (english_ ? 2 : 1); // twice the letters for the same words
            if (press && l.skip)
                l.pos = 1e9f;
            if (l.pos >= n) {
                l.pos = 1e9f;
                l.stage = 1;
                timer = l.ms / 1000.0;
            }
        }
        return;
    }
    if (l.stage == 1) {
        bool go = false;
        if (l.wait)
            go = press;
        else {
            timer -= 1 / 60.0;
            go = timer <= 0 || (press && l.skip && timer < l.ms / 1000.0 - 0.15);
        }
        if (!go)
            return;
        if (l.target == 0 && l.attr == 3) {
            l.stage = 2;
            return;
        }
        if (l.target == 0)
            has[0] = false;
        block = NONE;
        return;
    }
    l.alpha -= std::max(l.speed, 0.02f);
    if (l.alpha <= 0) {
        has[0] = false;
        block = NONE;
    }
}
bool Player::saveScreen(Input &in) {
    int n = saveUi == 4 ? (int)options.size() : 8;
    if (n < 1) {
        saveUi = 0;
        return true;
    }
    saveSel = std::max(0, std::min(saveSel, n - 1));
    if (in.up)
        saveSel = (saveSel + n - 1) % n, sound(2);
    if (in.down)
        saveSel = (saveSel + 1) % n, sound(2);
    bool hit = in.ok;
    if (in.mouse)
        for (int i = 0; i < n; i++)
            if (in.mx >= 40 && in.mx < 440 && in.my >= 52 + i * rowHeight() && in.my < 52 + (i + 1) * rowHeight()) {
                if (saveSel != i && !in.click)
                    saveSel = i;
                if (in.click) {
                    saveSel = i;
                    hit = true;
                }
            }
    if (in.back) {
        saveUi = 0;
        sound(1);
        return true;
    }
    if (saveUi == 4) {
        int d = in.right || in.wheel > 0 ? 1 : in.left || in.wheel < 0 ? -1 : 0;
        if (hit)
            d = in.click && in.mx < 300 ? -1 : 1;
        if (d) {
            options[saveSel].change(d);
            sound(2);
        }
        return true;
    }
    if (sure != saveSel)
        sure = -1;
    if (!hit)
        return true;
    int m = saveUi;
    if (m == 1 && sure != saveSel && !slotName(saveSel + 1).empty()) {
        sure = saveSel;
        sound(2);
        return true;
    }
    if (m == 1) {
        if (save(saveSel + 1)) {
            note = "保存";
            noteT = 90;
        }
        saveUi = 0;
        sound(0);
    } else if (!slotName(saveSel + 1).empty()) {
        saveUi = 0;
        load(saveSel + 1);
        sound(0);
    } else
        sound(8);
    return true;
    return true;
}
void Player::step(const Input &given) {
    Input in = given;
    frame++;
    if (noteT)
        noteT--;
    auto used = [&] {
        in.click = in.ok = in.back = in.items = in.up = in.down = in.left = in.right = in.tabL = in.tabR = false;
    }; // one press does one thing
    if (saveUi) {
        saveScreen(in);
        return;
    }
    if (block == MOVE) {
        fxT += 1000 / 60.0;
        if (fxT >= fxMs) {
            fx = 0;
            block = NONE;
        } else
            return;
    }
    if (block == WAITING) {
        timer -= 1 / 60.0;
        if (timer <= 0)
            block = NONE;
        else
            return;
    }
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
        shakeT += 17;
        if (shakeT >= shakeMs) {
            shakeT = 0;
            shake--;
        }
    }
    if (block == FADE) {
        if (veil == veilTo && !flashes && !shake)
            block = NONE;
        else
            return;
    }
    if (block == TEXT) {
        updateText(in);
        if (block == TEXT)
            return;
        used();
    }
    if (block == DIALOG) {
        int n = (int)ask.a.size();
        if (!n) {
            if (in.ok || in.click)
                block = NONE;
            return;
        }
        if (in.up)
            ask.sel = (ask.sel + n - 1) % n, sound(2);
        if (in.down)
            ask.sel = (ask.sel + 1) % n, sound(2);
        bool hit = in.ok;
        if (in.mouse)
            for (int i = 0; i < n; i++)
                if (in.mx >= ask.box.x && in.mx < ask.box.x + ask.box.w && in.my >= ask.rowY + i * 18 &&
                    in.my < ask.rowY + (i + 1) * 18) {
                    if (ask.sel != i) {
                        ask.sel = i;
                        sound(2);
                    }
                    hit = hit || in.click;
                }
        if (hit) {
            set(ask.var, ask.sel + 1);
            sound(0);
            block = NONE;
        } else if (in.back && ask.cancel) {
            set(ask.var, 0);
            sound(1);
            block = NONE;
        } else
            return;
        used();
    }
    bool ran = false;
    for (int guard = 0;;) {
        if (run.ev < 0) {
            if (queue.empty()) {
                if (ran || guard)
                    break;
                // every frame: the game's own counters first, then the scene's
                for (size_t i = 0; i < g.events.size(); i++)
                    if (g.events[i].flags == 1 && g.events[i].s.n > 1)
                        queue.push_back({(int)i, true, 0});
                for (size_t i = 0; i < g.scenes[scene].events.size(); i++)
                    if (g.scenes[scene].events[i].flags == 1 && g.scenes[scene].events[i].s.n > 1)
                        queue.push_back({(int)i, false, 0});
                ran = true;
                if (queue.empty())
                    break;
            }
            run = queue.front();
            queue.erase(queue.begin());
        }
        if (!exec())
            return;
        if (++guard > 200000) {
            errors++;
            lastError = "endless script in scene " + std::to_string(scene);
            run = Run();
            queue.clear();
            return;
        }
        if (block != NONE || saveUi)
            return;
    }
    idleScene = scene;
    const Scene &s = g.scenes[scene];
    // pointer
    if (in.mouse) {
        cx = in.mx;
        cy = in.my;
    } else {
        cx += in.sx * 3;
        cy += in.sy * 3;
    }
    cx = std::max(0.f, std::min(479.f, cx));
    cy = std::max(0.f, std::min(271.f, cy));
    if (in.back) {
        if (itemList) {
            itemList = false;
            pending = -1;
            sound(1);
        } else if (pending >= 0) {
            pending = -1;
            pendItem = -1;
            focus = 0;
            sound(1);
        } else if (folder > 0) {
            folder = -1;
            row = top = 0;
            sound(5);
        }
        return;
    }
    bool picking = s.direct || pending >= 0 || s.full;
    int r = regionAt(cx, cy);
    if (!s.full) {
        auto L = list();
        auto I = bag();
        bool inF = folder > 0 && tab == 0;
        int rows = inF ? 4 : 5, y0 = inF ? 73 : 54;
        if (in.items || (in.click && in.mouse && in.mx >= 342 && in.mx < 470 && in.my >= 25 && in.my < 49)) {
            itemList = !itemList;
            if (!itemList)
                pending = -1;
            itemRow = itemTop = 0;
            sound(6);
            return;
        }
        if (itemList) {
            int n = (int)I.size();
            if (in.up && n)
                itemRow = (itemRow + n - 1) % n, sound(2);
            if (in.down && n)
                itemRow = (itemRow + 1) % n, sound(2);
            itemTop = std::max(0, std::min(itemTop - in.wheel, std::max(0, n - 5)));
            if (in.up || in.down) {
                if (itemRow < itemTop)
                    itemTop = itemRow;
                if (itemRow >= itemTop + 5)
                    itemTop = itemRow - 4;
            }
            bool hit = in.ok;
            if (in.mouse)
                for (int i = 0; i < 5 && itemTop + i < n; i++)
                    if (in.mx >= 348 && in.mx < 464 && in.my >= 49 + 22 * i && in.my < 71 + 22 * i) {
                        itemRow = itemTop + i;
                        hit = hit || in.click;
                    }
            if (hit && itemRow < n) {
                int it = I[itemRow], c = pending;
                if (c < 0) {
                    for (size_t i = 0; i < g.cmds.size(); i++)
                        if (g.cmds[i].mode == 1) {
                            c = (int)i;
                            break;
                        }
                }
                const Command *k = command(c);
                itemList = false;
                if (k && k->mode == 3) {
                    pendItem = it;
                    focus = 1;
                    sound(0);
                    return;
                }
                pending = -1;
                sound(0);
                if (!fire(c, -1, it) && k && k->error) {
                    Line l;
                    l.id = k->error;
                    l.s = wrapText(text(l.id), 18);
                    l.target = 1;
                    l.wait = l.skip = true;
                    shown[1] = l;
                    has[1] = true;
                    active = 1;
                    block = TEXT;
                }
            }
            return;
        }
        if (in.click && in.mouse && in.mx >= 342 && in.mx < 470 && in.my >= 162 && in.my < 186) {
            tab ^= 1;
            row = top = 0;
            folder = -1;
            sound(4);
            return;
        }
        if (in.tabL || in.tabR) {
            tab ^= 1;
            row = top = 0;
            folder = -1;
            sound(4);
            return;
        }
        int n = (int)L.size();
        if (top > std::max(0, n - rows))
            top = std::max(0, n - rows);
        if (row >= n)
            row = std::max(0, n - 1);
        if (inF && in.click && in.mouse && in.mx >= 342 && in.mx < 470 && in.my >= 50 && in.my < 73) {
            folder = -1;
            row = top = 0;
            sound(5);
            return;
        }
        if (in.mouse && in.mx >= 342) {
            top = std::max(0, std::min(top - in.wheel, std::max(0, n - rows)));
            for (int i = 0; i < rows && top + i < n; i++)
                if (in.mx >= 348 && in.mx < 464 && in.my >= y0 + 22 * i && in.my < y0 + 22 + 22 * i) {
                    row = top + i;
                    if (in.click) {
                        choose(L[row]);
                        return;
                    }
                }
        }
        if (!picking && !in.mouse) {
            if (in.left || in.right) {
                tab ^= 1;
                row = top = 0;
                folder = -1;
                sound(4);
                return;
            }
            if (n) {
                if (in.up)
                    row = (row + n - 1) % n, sound(2);
                if (in.down)
                    row = (row + 1) % n, sound(2);
                if (row < top)
                    top = row;
                if (row >= top + rows)
                    top = row - rows + 1;
                if (in.ok) {
                    choose(L[row]);
                    return;
                }
            }
            return;
        }
    }
    if (picking && !in.mouse) {
        float d = in.up || in.down || in.left || in.right ? 9.f : 0;
        if (in.left)
            cx -= d;
        if (in.right)
            cx += d;
        if (in.up)
            cy -= d;
        if (in.down)
            cy += d;
    }
    if (picking && (in.click || in.ok))
        useRegion(r);
}
// ---------------------------------------------------------------- saves
static std::string path(const std::string &d, int n) {
    char b[32];
    snprintf(b, 32, "/slot%02d.sav", n);
    return d + b;
}
struct Out {
    Bytes b;
    void i(int v) {
        for (int k = 0; k < 4; k++)
            b.push_back((uint8_t)(v >> (8 * k)));
    }
    void s(const std::string &x) {
        i((int)x.size());
        b.insert(b.end(), x.begin(), x.end());
    }
};
struct In {
    Bytes b;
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
    std::string s() {
        int n = i();
        if (n < 0 || p + n > b.size()) {
            bad = true;
            return "";
        }
        std::string x((char *)&b[p], n);
        p += n;
        return x;
    }
};
Bytes Player::pack() const {
    Out o;
    o.i(0x31535641);
    o.s(g.title);
    std::string nm;
    for (auto &q : g.groups)
        if (q.type == 2 && q.list < (int)g.textLists.size()) {
            int v = get(q.var);
            auto &t = g.textLists[q.list];
            if (v >= 0 && v < (int)t.size())
                nm = text(t[v] & 0xfff);
        }
    o.s(now() + "  " + nm);
    o.i((int)vars.size());
    for (int v : vars)
        o.i(v);
    auto R = [&](const Run &r) {
        o.i(r.ev);
        o.i(r.global);
        o.i(r.pc);
    };
    auto Q = [&](const std::vector<Run> &q) {
        o.i((int)q.size());
        for (auto &r : q)
            R(r);
    };
    auto V = [&](const std::vector<int> &v) {
        o.i((int)v.size());
        for (int x : v)
            o.i(x);
    };
    o.i(scene);
    R(run);
    Q(queue);
    V(local);
    V(std::vector<int>(gone.begin(), gone.end()));
    for (int x : tmp)
        o.i(x);
    o.i((int)stack.size());
    for (auto &l : stack) {
        o.i(l.scene);
        R(l.run);
        Q(l.queue);
        V(l.local);
    }
    o.i(snd->bgmId);
    o.i(snd->bgmVol);
    o.i(has[1]);
    o.s(shown[1].s);
    {
        auto l = snd->loops();
        o.i((int)l.size());
        for (auto &x : l) {
            o.i(x.first);
            o.i(x.second);
        }
    }
    return o.b;
}
static std::string now() {
    time_t t = time(nullptr);
    char b[40];
    strftime(b, 40, "%Y-%m-%d %H:%M", localtime(&t));
    return b;
}
std::string Player::saveFile(int slot) const {
    return path(saveDir, slot);
}
bool Player::save(int slot) {
    Out o;
    o.b = pack();
    std::string p = path(saveDir, slot), t = p + ".new";
    FILE *f = open_utf8(t, true);
    if (!f)
        return false;
    bool k = fwrite(o.b.data(), 1, o.b.size(), f) == o.b.size();
    k = fclose(f) == 0 && k;
    if (!k)
        return false;
    return replace_utf8(t, p);
}
static bool readAll(const std::string &p, Bytes &b) {
    FILE *f = open_utf8(p);
    if (!f)
        return false;
    uint8_t t[4096];
    size_t n;
    while ((n = fread(t, 1, 4096, f)))
        b.insert(b.end(), t, t + n);
    fclose(f);
    return true;
}
std::string Player::slotName(int slot) {
    In r;
    if (!readAll(path(saveDir, slot), r.b) || r.i() != 0x31535641 || r.s() != g.title)
        return "";
    std::string n = r.s();
    return r.bad ? "" : n.empty() ? "-" : n;
}
bool Player::load(int slot) {
    Bytes b;
    return readAll(path(saveDir, slot), b) && unpack(b);
}
bool Player::unpack(const Bytes &data) {
    In r;
    r.b = data;
    if (r.i() != 0x31535641 || r.s() != g.title)
        return false;
    r.s();
    std::vector<int> v(std::max(0, std::min(r.i(), 100000)));
    for (int &x : v)
        x = r.i();
    if (v.size() != vars.size())
        return false;
    auto R = [&] {
        Run q;
        q.ev = r.i();
        q.global = r.i() != 0;
        q.pc = r.i();
        return q;
    };
    auto Q = [&] {
        std::vector<Run> q(std::max(0, std::min(r.i(), 9999)));
        for (auto &x : q)
            x = R();
        return q;
    };
    auto V = [&] {
        std::vector<int> q(std::max(0, std::min(r.i(), 9999)));
        for (int &x : q)
            x = r.i();
        return q;
    };
    int s = r.i();
    Run ru = R();
    auto q = Q();
    auto lo = V();
    auto go_ = V();
    int t[256];
    for (int &x : t)
        x = r.i();
    std::vector<Level> st(std::max(0, std::min(r.i(), 16)));
    for (auto &l : st) {
        l.scene = r.i();
        l.run = R();
        l.queue = Q();
        l.local = V();
        if (l.scene < 0 || l.scene >= (int)g.scenes.size())
            return false;
    }
    int bg = r.i(), bv = r.i(), h = r.i();
    std::string w = r.s();
    std::vector<std::pair<int, int>> lp;
    if (!r.bad && r.p < r.b.size()) {
        int n = r.i();
        for (int i = 0; i < n && i < 24; i++) {
            int a = r.i(), b = r.i();
            lp.push_back({a, b});
        }
    }
    if (r.bad || s < 0 || s >= (int)g.scenes.size())
        return false;
    remember(out);
    vars = v;
    enter(s, false);
    run = ru;
    queue = q;
    local = lo;
    gone = std::set<int>(go_.begin(), go_.end());
    memcpy(tmp, t, sizeof tmp);
    stack = st;
    has[0] = false;
    has[1] = h != 0;
    shown[1] = Line();
    shown[1].s = w;
    shown[1].stage = 1;
    shown[1].pos = 1e9f;
    tab = row = top = 0;
    folder = -1;
    veil = veilTo = 0;
    block = MOVE;
    fx = 2;
    fxT = 0;
    fxMs = 600;
    fxCol = 0;
    snd->stopAll();
    if (bg >= 0)
        music(bg, bv, 0, 500);
    for (auto &x : lp)
        snd->play(x.first, x.second);
    return true;
}
// ---------------------------------------------------------------- drawing
void Player::blit(ImagePtr m, int sx, int sy, int w, int h, float dx, float dy, float a) {
    Op o;
    o.im = m;
    o.u = sx;
    o.v = sy;
    o.w = w;
    o.h = h;
    o.x = dx;
    o.y = dy;
    o.a = a;
    o.l = (float)clipL;
    o.r = (float)clipR;
    cv.add(o);
}
void Player::fill(int x, int y, int w, int h, uint32_t c, float a) {
    Op o;
    o.x = (float)x;
    o.y = (float)y;
    o.w = w;
    o.h = h;
    o.col = c & 0xffffff;
    o.a = a;
    o.l = (float)clipL;
    o.r = (float)clipR;
    cv.add(o);
}
void Player::place(const ShotPtr &p, float a, float dx, float dy, float l, float t, float r, float b) {
    Op o;
    o.kind = Op::SHOT;
    o.shot = p;
    o.a = a;
    o.x = dx;
    o.y = dy;
    o.l = l;
    o.t = t;
    o.r = r;
    o.b = b;
    cv.add(o);
}
void Player::remember(const ShotPtr &p) { // the picture that the next effect starts from
    before = p->deep > 12 && plain ? plain : p;
}
void Player::sprite(const char *n, int x, int y, float a) {
    auto i = spr.find(n);
    if (i == spr.end() || i->second.t < 0 || i->second.t > 3)
        return;
    const Spr &s = i->second;
    blit(borrowed(tex[s.t]), s.x, s.y, s.w, s.h, x, y, a);
}
void Player::put(const char *n, float a) {
    auto i = pos.find(n);
    if (i == pos.end())
        return;
    const Pos &p = i->second;
    auto s = spr.find(p.s);
    if (s == spr.end())
        return;
    for (int y = 0; y < std::max(1, p.ny); y++)
        for (int x = 0; x < std::max(1, p.nx); x++)
            sprite(p.s.c_str(), p.x + x * s->second.w, p.y + y * s->second.h, a);
}
ImagePtr Player::shape(int code) {
    auto i = shapes.find(code);
    if (i != shapes.end())
        return i->second;
    auto make = [&](int u, int v, int w, int h, int t, int pl) {
        auto m = std::make_shared<Image>();
        m->w = w;
        m->h = h;
        m->px.assign(std::max(0, w * h), 0xffffff);
        for (int j = 0; j < h; j++)
            for (int k = 0; k < w; k++)
                m->px[j * w + k] |= plt[pl * 256 + fontIx[t][(v + j) * 512 + u + k]] & 0xff000000;
        return shapes[code] = m;
    };
    if (code >> 16)
        return make((code & 15) * 16, (code >> 4 & 15) * 16, 16, 16, 1, 3);
    int n = rd16(&ccm[16]);
    uint32_t ro = rd32(&ccm[20]), go = rd32(&ccm[24]);
    const uint8_t *e = nullptr;
    for (int i = 0; i < n; i++) {
        const uint8_t *q = &ccm[ro + 12 * i];
        uint32_t s = rd32(q), t = rd32(q + 4);
        if ((uint32_t)code >= s && (uint32_t)code <= t) {
            e = &ccm[go + 24 * (rd32(q + 8) + code - s)];
            break;
        }
    }
    if (!e)
        return shapes[code] = nullptr;
    int u = (int)(rdf(e) * 512 + .5f), v = (int)(rdf(e + 4) * 512 + .5f), w = (int)(rdf(e + 8) * 512 + .5f) - u,
        h = (int)(rdf(e + 12) * 512 + .5f) - v, pg = rd16(e + 22);
    return make(u, v, w, h, pg >> 2 & 1, pg & 3);
}
void Player::glyph(int code, int x, int y, uint32_t col, float a) {
    ImagePtr m = shape(code);
    if (!m)
        return;
    blit(m, 0, 0, m->w, m->h, (float)x, (float)y, a);
    cv.ops.back().mono = true;
    cv.ops.back().col = col & 0xffffff;
}
void Player::sharp(int code, TypeFace::Style style, float x, float y, uint32_t col, float a, bool bold, bool shadow) {
    float px, py;
    auto L = face->letter(code, style, bold, 16 * zoom, x * zoom, y * zoom, px, py);
    if (!L || !L->body)
        return;
    Op o;
    o.kind = Op::QUAD;
    o.text = true;
    o.w = L->body->w;
    o.h = L->body->h;
    o.x = px / zoom;
    o.y = py / zoom;
    o.dw = o.w / zoom;
    o.dh = o.h / zoom;
    o.l = (float)clipL;
    o.r = (float)clipR;
    if (shadow) {
        o.im = L->shade;
        o.col = (uint32_t)(a * .8f * 255 + .5f) << 24;
        cv.add(o);
    }
    o.im = L->body;
    o.col = (uint32_t)(a * 255 + .5f) << 24 | (col & 0xffffff);
    cv.add(o);
}
struct Walker {
    const std::string &s;
    size_t i = 0;
    int code = 0;
    int kind = 0;
    uint32_t col = 0;
    std::string tag; // kind 1 letter, 2 line end, 3 color, 4 color back, 5 bold, 6 other
    bool next() {
        if (i >= s.size())
            return false;
        unsigned char c = s[i];
        if (c == '\n') {
            i++;
            kind = 2;
            return true;
        }
        if (c == '#' && i + 1 < s.size()) {
            char t = s[i + 1];
            if (t == '#') {
                i += 2;
                code = '#';
                kind = 1;
                return true;
            }
            i += 2;
            std::string a;
            if (i < s.size() && s[i] == '[') {
                size_t e = s.find(']', i);
                if (e != std::string::npos) {
                    a = s.substr(i + 1, e - i - 1);
                    i = e + 1;
                }
            }
            tag = a;
            if (t == 'c') {
                if (a.empty())
                    kind = 4;
                else {
                    kind = 3;
                    uint32_t v = (uint32_t)strtoul(a.c_str(), 0, 16);
                    col = (v >> 16 & 255) | (v & 0xff00) | (v & 255) << 16;
                }
            } else if (t == 'b')
                kind = 5;
            else
                kind = 6;
            return true;
        }
        if (c == 1) { // a list in columns: all letters as wide as in Japanese
            i++;
            kind = 7;
            return true;
        }
        if (lead(c) && i + 1 < s.size()) {
            code = c << 8 | (unsigned char)s[i + 1];
            i += 2;
        } else {
            code = c;
            i++;
        }
        kind = 1;
        return true;
    }
};
int Player::count(const std::string &s) const {
    Walker w{s};
    int n = 0;
    while (w.next())
        n += w.kind == 1;
    return n;
}
int Player::width(const std::string &s, bool own) const {
    Walker w{s};
    const bool natural = face && !own && (english_ || TypeFace::western(s));
    float n = 0, m = 0;
    bool bold = false, fixed = false;
    while (w.next()) {
        if (w.kind == 1)
            n += (fixed ? w.code > 255 ? 16 : 8
                  : natural && face->natural(w.code)
                      ? face->advance(w.code, w.i < s.size() ? (unsigned char)s[w.i] : 0, zoom)
                      : letter(w.code)) +
                 (!fixed && bold && english_ && w.code < 256);
        if (w.kind == 7)
            fixed = true;
        if (w.kind == 5)
            bold = !bold;
        if (w.kind == 2) {
            m = std::max(m, n);
            n = 0;
        }
    }
    return (int)ceilf(std::max(m, n) - .01f);
}
std::string Player::wrapText(const std::string &s, int cols) const {
    std::string o;
    if (english_) { // whole words, and lines go on below the start of the text
        const int most = cols * 16;
        for (size_t i = 0; i <= s.size();) {
            size_t e = std::min(s.find('\n', i), s.size());
            std::string line = s.substr(i, e - i), in, now;
            while (line.compare(0, 2, "\x81\x40") == 0) {
                in += "\x81\x40";
                line.erase(0, 2);
            }
            now = in;
            for (size_t j = 0; j < line.size();) {
                size_t k = line.find(' ', j == 0 ? 0 : j + 1);
                std::string word = line.substr(j, k == std::string::npos ? k : k - j);
                j = k == std::string::npos ? line.size() : k;
                if (now.size() > in.size() && width(now + word) > most) {
                    o += now + '\n';
                    now = in;
                    word.erase(0, word.find_first_not_of(' '));
                }
                now += word;
            }
            o += now;
            if (e == s.size())
                break;
            o += '\n';
            i = e + 1;
        }
        return o;
    }
    Walker w{s};
    int x = 0;
    size_t a = 0;
    while (w.next()) {
        int c = w.kind == 1 ? (w.code > 255 ? 2 : 1) : 0;
        if (w.kind == 2)
            x = 0;
        if (c && x + c > cols * 2) {
            o += '\n';
            x = 0;
        }
        x += c;
        o += s.substr(a, w.i - a);
        a = w.i;
    }
    return o;
}
int Player::say(const std::string &s, int x, int y, uint32_t col, float a, int limit, int wrap, int lh, bool sh) {
    Walker w{s};
    float cx_ = (float)x;
    int n = 0;
    uint32_t c = col;
    bool bold = false, fixed = false;
    int last = 0;
    const bool natural = face && (english_ || TypeFace::western(s));
    const auto style = TypeFace::japanese(s) ? TypeFace::JAPANESE : TypeFace::PLAIN;
    (void)wrap;
    while (w.next()) {
        if (w.kind == 1) {
            int code = w.code == '"' && TypeFace::opens(last) ? TypeFace::OPEN : w.code;
            last = w.code;
            if (n++ >= limit)
                break;
            const bool nat = natural && !fixed && face->natural(code);
            float g_ = (fixed ? w.code > 255 ? 16 : 8
                        : nat ? face->advance(code, w.i < s.size() ? (unsigned char)s[w.i] : 0, zoom)
                              : letter(w.code)) +
                       (!fixed && bold && english_ && w.code < 256);
            if (w.code == 0x8140 || w.code == ' ') {
            } else if (face && (nat || face->has(code))) {
                sharp(code, nat ? TypeFace::NATURAL : style, cx_, (float)y, c, a, bold, sh);
            } else {
                int left = !fixed && english_ && w.code < 128 ? inkL[w.code] : 0, X = (int)cx_ - left;
                if (sh)
                    glyph(w.code, X + 1, y + 1, 0, a * 0.8f);
                glyph(w.code, X, y, c, a);
                if (bold)
                    glyph(w.code, X + 1, y, c, a);
            }
            cx_ += g_;
        } else if (w.kind == 2) {
            cx_ = (float)x;
            last = 0;
            y += lh;
        } else if (w.kind == 3)
            c = w.col;
        else if (w.kind == 4)
            c = col;
        else if (w.kind == 5)
            bold = !bold;
        else if (w.kind == 7)
            fixed = true;
    }
    return y;
}
void Player::center(const std::string &s, int x, int y, uint32_t col, float a) {
    say(s, x - width(s) / 2, y, col, a);
}
void Player::label(const std::string &s, int x, int y, int w, uint32_t col, float a, bool chosen, bool middle) {
    int full = width(s), left = middle ? x - w / 2 : x;
    if (!english_ || full <= w) {
        say(s, middle ? x - full / 2 : x, y, col, a);
        return;
    }
    if (chosen) {
        int over = full - w + 2, t = frame % (over * 2 + 120);
        clipL = left;
        clipR = left + w;
        say(s, left - std::max(0, std::min(over, (t - 60) / 2)), y, col, a);
        clipL = 0;
        clipR = W;
        return;
    }
    std::string c = s;
    while (!c.empty() && width(c + "...") > w)
        c.pop_back();
    while (!c.empty() && c.back() == ' ')
        c.pop_back();
    say(c + "...", left, y, col, a);
}
int Player::letter(int code) const {
    return code > 255 ? 16 : !english_ || code > 127 ? 8 : code == ' ' ? 5 : inkW[code] ? inkW[code] + 1 : 8;
}
void Player::box(int x, int y, int w, int h) {
    for (int j = 0; j < h; j += 8)
        for (int i = 0; i < w; i += 8)
            sprite("V_HW_BASE", x + i, y + j);
    auto H_ = [&](const char *l, const char *m, const char *r, int yy) {
        for (int i = 0; i < w; i += 8)
            sprite(m, x + i, yy);
        sprite(l, x - 16, yy);
        sprite(r, x + w, yy);
    };
    H_("V_HW_TL", "V_HW_TM", "V_HW_TR", y - 16);
    H_("V_HW_BL", "V_HW_BM", "V_HW_BR", y + h);
    for (int j = 0; j < h; j += 8) {
        sprite("V_HW_LM", x - 16, y + j);
        sprite("V_HW_RM", x + w, y + j);
    }
    sprite("V_HW_TLM", x, y - 16);
    sprite("V_HW_TRM", x + w - 32, y - 16);
    sprite("V_HW_BLM", x, y + h);
    sprite("V_HW_BRM", x + w - 32, y + h);
    if (h >= 32) {
        sprite("V_HW_LTM", x - 16, y);
        sprite("V_HW_LBM", x - 16, y + h - 32);
        sprite("V_HW_RTM", x + w, y);
        sprite("V_HW_RBM", x + w, y + h - 32);
    }
}
static void scale(const Image &s, Image &d, int w, int h) {
    d.w = w;
    d.h = h;
    d.px.resize(w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float fx = (x + .5f) * s.w / w - .5f, fy = (y + .5f) * s.h / h - .5f;
            int ix = std::max(0, (int)floorf(fx)), iy = std::max(0, (int)floorf(fy));
            float a = std::max(0.f, fx - ix), b = std::max(0.f, fy - iy);
            int jx = std::min(s.w - 1, ix + 1), jy = std::min(s.h - 1, iy + 1);
            uint32_t r = 0xff000000;
            for (int c = 0; c < 24; c += 8) {
                float v = ((s.at(ix, iy) >> c & 255) * (1 - a) + (s.at(jx, iy) >> c & 255) * a) * (1 - b) +
                          ((s.at(ix, jy) >> c & 255) * (1 - a) + (s.at(jx, jy) >> c & 255) * a) * b;
                r |= (uint32_t)(v + .5f) << c;
            }
            d.px[y * w + x] = r;
        }
}
ImagePtr Player::picture(int s) {
    auto i = pics.find(s);
    if (i != pics.end())
        return i->second;
    if (pics.size() > 12)
        pics.clear();
    Image m, o;
    const Scene &c = g.scenes[s];
    int w = c.full ? 480 : 320, h = c.full ? 272 : 180;
    if (c.jpg && jpg_decode(c.jpg, c.jpgSize, m)) {
        if (m.w == w && m.h == h)
            o = m;
        else {
            scale(m, o, w, h);
            o.picture = true;
            o.number = picture_number(m);
        }
    } else {
        o.w = w;
        o.h = h;
        o.px.assign(w * h, 0xff000000);
    }
    return pics[s] = std::make_shared<Image>(std::move(o));
}
ImagePtr Player::pictureAt(int i, std::string &name) {
    if (i < 6) {
        static const char *const N[] = {"skin_1", "skin_2", "skin_3", "buttons", "cursor", "status"};
        const Image *m = i < 4 ? &tex[i] : i == 4 ? &icon : &g.sub;
        name = N[i];
        return m->ok() ? borrowed(*m) : nullptr;
    }
    i -= 6;
    char b[20];
    snprintf(b, 20, "%03d", i);
    name = b;
    auto m = std::make_shared<Image>();
    if (i >= (int)g.scenes.size() || !g.scenes[i].jpg || !jpg_decode(g.scenes[i].jpg, g.scenes[i].jpgSize, *m))
        return nullptr;
    return m;
}
void Player::drawSaves() {
    const uint32_t white = 0xffffff, gray = 0xa0a0a0;
    if (saveUi) {
        fill(0, 0, W, H, 0, .6f);
        box(40, 24, 400, 224);
        fill(40, 24, 400, 224, 0x201808, .75f);
        center(saveUi == 1 ? "Save" : saveUi == 4 ? "Settings" : "Load", 240, 28, white);
        for (int i = 0; saveUi == 4 && i < (int)options.size(); i++) {
            int y = 53 + i * rowHeight();
            if (i == saveSel)
                fill(36, y - 3 + (24 - rowHeight()) / 2, 408, rowHeight() - 2, 0xc0a060, .5f);
            say(options[i].name, 60, y, white);
            say("<", 296, y, gray);
            center(options[i].value(), 358, y, white);
            say(">", 412, y, gray);
        }
        for (int i = 0; saveUi != 4 && i < 8; i++) {
            std::string n = slotName(i + 1);
            if (saveUi == 1 && i == sure)
                n = "Overwrite?";
            if (i == saveSel)
                fill(36, 50 + i * 24, 408, 22, 0xc0a060, .5f);
            char b[24];
            snprintf(b, 24, "%d", i + 1);
            say(b, 52, 53 + i * 24, white);
            say(n.empty() ? "---" : n, 84, 53 + i * 24, n.empty() ? gray : white);
        }
    }
}
void Player::render() {
    cv = Shot();
    const Scene &s = g.scenes[scene];
    const uint32_t white = 0xffffff, gray = 0xa0a0a0;
    bool free_ = idle();
    uint32_t tc = g.skin.size() > 32 ? rd32(&g.skin[16]) & 0xffffff : white;
    if (!tc)
        tc = white;
    if (s.full) {
        ImagePtr m = picture(scene);
        blit(m, 0, 0, m->w, m->h, 0, 0);
    } else {
        for (int i = 1; i <= 4; i++) {
            char n[8];
            snprintf(n, 8, "BG_%d_A", i);
            put(n);
        }
        ImagePtr m = picture(scene);
        blit(m, 0, 0, m->w, m->h, 8 + (shake % 2 ? shakeW : shake ? -shakeW : 0), 8);
        if (veil > 0 && veilPic)
            fill(8, 8, 320, 180, veilCol, veil);
        if ((pending >= 0 || s.direct) && free_) {
            int r = regionAt(cx, cy);
            if (valid(r) && s.rect) {
                int w = 320 / s.cols, h = 180 / s.rows, x = 8 + r % s.cols * w, y = 8 + r / s.cols * h;
                fill(x, y, w, h, white, .3f);
            }
        }
        put("SDT_SW_T");
        put("SDT_SW_B");
        put("SDT_SW_L");
        put("SDT_SW_R");
        put("SDT_MW");
        put("SDT_ICW");
        put("SDT_CW_BASE");
        for (auto &q : g.groups) {
            int v = get(q.var);
            if (q.type == 0 && q.list < (int)g.rects.size() && v >= 0 && v < (int)g.rects[q.list].size()) {
                Rect r = g.rects[q.list][v];
                blit(borrowed(g.sub), r.x, r.y, r.w, r.h, 340 + q.x, 200 + q.y);
            } else if (q.type == 2 && q.list < (int)g.textLists.size()) {
                auto &t = g.textLists[q.list];
                if (v >= 0 && v < (int)t.size())
                    label(text(t[v] & 0xfff), 340 + q.x, 200 + q.y, english_ ? 128 - q.x : 999, tc, 1, true, false);
            }
        }
        put("SDT_CW_T");
        put("SDT_CW_B");
        put("SDT_CW_L");
        put("SDT_CW_R");
        put("SDT_KG");
        // right side: items, commands, tabs
        bool live = idleScene == scene;
        float dim = free_ ? 1 : .55f;
        put("SDT_IL_BTN");
        center(g.itemTab, 406, 29, tc, dim);
        bool inF = folder > 0 && tab == 0;
        put(inF ? "SDT_CT_BASE_O" : "SDT_CT_BASE_C");
        put(tab ? "SDT_CT_C" : "SDT_CT_A");
        center(tab ? g.tabLocal : g.tabGlobal, tab ? 412 : 400, 166, tc, dim);
        auto L = list();
        int rows = inF ? 4 : 5, y0 = inF ? 73 : 54;
        if (inF)
            center(g.folders[folder].name, 406, 55, tc, dim);
        if (live)
            for (int i = 0; i < rows && top + i < (int)L.size(); i++) {
                bool on = top + i == row && free_, f = L[top + i].kind == 1;
                sprite(f ? (on ? "V_CTF_BTN_ON" : "V_CTF_BTN_OFF") : (on ? "V_CT_BTN_ON" : "V_CT_BTN_OFF"), 348,
                       y0 + 22 * i, dim);
                label(L[top + i].name, 406, y0 + 3 + 22 * i, 112,
                      pending >= 0 && L[top + i].id == pending && L[top + i].kind == 0 ? 0x60e0ff
                      : on                                                             ? white
                                                                                       : tc,
                      dim, on);
            }
        if (live && top > 0)
            put(inF ? "SDT_SG_CTF_U" : "SDT_SG_CT_U");
        if (live && top + rows < (int)L.size())
            put(inF ? "SDT_SG_CTF_D" : "SDT_SG_CT_D");
        if (itemList) {
            auto I = bag();
            put("SDT_IL");
            center(g.itemTab, 406, 30, tc);
            for (int i = 0; i < 5 && itemTop + i < (int)I.size(); i++) {
                bool on = itemTop + i == itemRow;
                sprite(on ? "V_I_BTN_ON" : "V_I_BTN_OFF", 348, 49 + 22 * i);
                label(g.items[I[itemTop + i]].name, 406, 52 + 22 * i, 112, on ? white : tc, 1, on);
            }
            if (I.empty())
                center(english_ ? "Empty" : "\x82\xc8\x82\xb5", 406, 96, gray);
            if (itemTop > 0)
                put("SDT_SG_IL_U");
            if (itemTop + 5 < (int)I.size())
                put("SDT_SG_IL_D");
        }
        if (has[1]) {
            const Line &l = shown[1];
            std::string t = l.s; // the newest three lines are shown
            int n = (int)std::min(l.pos, 1e6f);
            Walker w{t};
            int ln = 0, c = 0;
            std::vector<size_t> st{0};
            while (w.next()) {
                if (w.kind == 1 && c++ >= n)
                    break;
                if (w.kind == 2) {
                    ln++;
                    st.push_back(w.i);
                }
            }
            // English may need a fourth line
            int rows = english_ && std::count(t.begin(), t.end(), '\n') >= 3 ? 4 : 3;
            size_t from = ln >= rows ? st[ln - rows + 1] : 0;
            int skip = count(t.substr(0, from));
            say(t.substr(from), 18, rows == 4 ? 198 : 201, tc, l.alpha, n - skip, 99, rows == 4 ? 14 : 18);
            if (free_ && s.direct && !places.empty() && ln == 0) // the maps have Japanese names in the picture
                say(spot(regionAt(cx, cy)), 18, 219, white);
            if (block == TEXT && active == 1 && l.stage == 1 && l.wait)
                put(frame / 20 % 2 ? "SDT_MW_BTN_PUSH" : "SDT_MW_BTN");
        }
    }
    if (veil > 0 && (!veilPic || s.full))
        fill(0, 0, W, H, veilCol, veil);
    if (has[0]) {
        const Line &l = shown[0];
        int x = s.full ? 16 : 24, y = s.full ? 1 : 8;
        say(l.s, x, y, white, l.alpha, (int)std::min(l.pos, 1e6f));
        if (block == TEXT && active == 0 && l.stage == 1 && l.wait)
            sprite(frame / 20 % 2 ? "V_SYS_BTN_MARU_PUSH" : "V_SYS_BTN_MARU", s.full ? 450 : 300, s.full ? 244 : 162);
    }
    if (block == DIALOG) {
        int x = ask.box.x, y = ask.box.y, w = ask.box.w, h = ask.box.h;
        if (ask.back || ask.frame)
            box(x, y, w, h);
        say(ask.q, x + (w - width(ask.q)) / 2, y + 1, white);
        for (size_t i = 0; i < ask.a.size(); i++) {
            if ((int)i == ask.sel)
                fill(x - 4, ask.rowY + (int)i * 18, w + 8, 17, 0xc0a060, .55f);
            center(ask.a[i], x + w / 2, ask.rowY + (int)i * 18 + 1, (int)i == ask.sel ? white : 0xd0d0d0);
        }
    }
    if (free_ && (pending >= 0 || s.direct || s.full) && icon.ok() && !itemList) {
        int r = regionAt(cx, cy);
        int f = frame / 6 % 4;
        blit(borrowed(icon), f * 32, valid(r) ? 0 : 32, 32, 32, cx - 16, cy - 16);
    }
    drawSaves();
}
void Player::draw() {
    render();
    ShotPtr now = plain = finished();
    if (fx && block == MOVE) {
        float t = (float)(fxT / fxMs);
        cv = Shot();
        if (fx == 1) {
            place(before);
            place(now, t);
        } else {
            place(t < .5f ? before : now);
            fill(0, 0, W, H, fxCol, t < .5f ? t * 2 : 2 - t * 2);
        }
    }
    out = finished();
}
std::vector<Input> Player::choices() {
    std::vector<Input> v;
    auto at = [&](float x, float y) {
        Input i;
        i.mouse = i.click = true;
        i.mx = x;
        i.my = y;
        v.push_back(i);
    };
    if (block == DIALOG) {
        for (size_t i = 0; i < ask.a.size(); i++)
            at(ask.box.x + 4, ask.rowY + (int)i * 18 + 8);
        if (ask.a.empty())
            at(9, 9);
        return v;
    }
    if (!idle())
        return v;
    const Scene &s = g.scenes[scene];
    if (itemList) {
        int n = (int)bag().size();
        for (int i = 0; i < 5 && itemTop + i < n; i++)
            at(400, 60 + 22 * i);
        Input b;
        b.back = true;
        v.push_back(b);
        return v;
    }
    if (!s.full && !s.direct && pending < 0) {
        int n = (int)list().size(), rows = folder > 0 && tab == 0 ? 4 : 5;
        for (int i = 0; i < rows && top + i < n; i++)
            at(400, (folder > 0 && tab == 0 ? 73 : 54) + 10 + 22 * i);
        if (n > rows) {
            Input w;
            w.mouse = true;
            w.mx = 400;
            w.my = 100;
            w.wheel = -3;
            v.push_back(w);
            w.wheel = 3;
            v.push_back(w);
        }
        at(400, 172);
        if (!bag().empty())
            at(400, 35);
        if (folder > 0)
            at(400, 60);
        return v;
    }
    std::set<uint64_t> done;
    int w = s.full ? 480 : 320, h = s.full ? 272 : 180, o = s.full ? 0 : 8;
    for (int r = 0; r < s.rows * s.cols && r < 400; r++)
        if (valid(r)) {
            uint64_t m = 0;
            int k = 0;
            for (auto &e : s.events) {
                if (e.flags & 4 && e.mask[r >> 3] >> (7 - (r & 7)) & 1)
                    m |= 1ull << (k & 63);
                k++;
            }
            if (done.insert(m).second || rand() % 40 == 0)
                at(o + (r % s.cols + .5f) * w / s.cols, o + (r / s.cols + .5f) * h / s.rows);
        }
    if (!s.direct) {
        Input b;
        b.back = true;
        v.push_back(b);
    }
    return v;
}
// everything the current scene reacts to, with commands and items the player has right now
std::vector<Player::Plan> Player::plans() const {
    std::vector<Plan> v;
    const Scene &s = g.scenes[scene];
    auto I = bag();
    auto look = [&](const std::vector<Event> &E) {
        for (auto &e : E) {
            if (e.flags & 3)
                continue;
            bool c = e.flags & 0x10, r = e.flags & 4, t = e.flags & 8;
            if (c) {
                if (e.cmd >= 3000 ? std::find(local.begin(), local.end(), e.cmd) == local.end() : gone.count(e.cmd) > 0)
                    continue;
            } else if (!s.direct && !s.full)
                continue;
            if (t && std::find(I.begin(), I.end(), e.item) == I.end())
                continue;
            int reg = -1;
            if (r) {
                std::vector<int> o;
                for (int i = 0; i < s.rows * s.cols && i < 400; i++)
                    if (e.mask[i >> 3] >> (7 - (i & 7)) & 1 && valid(i))
                        o.push_back(i);
                if (o.empty())
                    continue;
                reg = o[rand() % o.size()];
            }
            v.push_back({c ? e.cmd : -1, t ? e.item : -1, reg});
        }
    };
    look(s.events);
    look(g.events);
    return v;
}
void Player::act(const Plan &a) {
    pending = pendItem = -1;
    itemList = false;
    fire(a.cmd, a.region, a.item);
}
