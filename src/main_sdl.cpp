// The Windows program: window, sound, controls and finding the disc. The game itself is in player.cpp.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "player.h"
#include "gpu.h"
#ifdef KFA
#include "kf.h"
#endif
#include <atomic>
#include <utility>
#include <cstring>
#include <set>
#include <ctime>
static const char *const VERSION = "0.4.0";
static Disc disc;
static Sound snd; // the game stops its sound when it ends, so it has to be made first
#ifdef KFA
static KField game;
static const char *const NAME = "Verdite Additional",
                         *const ASK = "Select an .iso file of King's Field Additional I or II.",
                         *const WRONG = "This file is not King's Field Additional I or II.";
#else
static Player game;
static const char *const NAME = "Adventure Player", *const ASK = "Select your Adventure Player (Japan) .iso file.",
                         *const WRONG = "This file is not Adventure Player (Japan).";
#endif
static Keys keys;
static std::string base, isoPath;
#ifdef KFA
static int gameNo = 1;
static std::string paths[2], others[2];
static bool wantEnglish = true; // [0] Japanese, [1] English
#else
static int gameNo = 2;
static std::string workbook;
static bool wantEnglish = true;
#endif
static bool full = false, smooth = true, native = true, modern = true; // modern: the sharp font
static TypeFace face;
static bool customPics = true;
static Pictures pictures;
static std::string readText(const std::string &p) {
    std::string s;
    if (FILE *f = open_utf8(p)) {
        char b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)))
            s.append(b, n);
        fclose(f);
    }
    return s;
}
static void loadIni() {
    std::string s = readText(base + "settings.ini");
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find('\n', i);
        if (e == std::string::npos)
            e = s.size();
        std::string l = s.substr(i, e - i);
        i = e + 1;
        while (!l.empty() && (l.back() == '\r' || l.back() == ' '))
            l.pop_back();
        size_t q = l.find('=');
        if (q == std::string::npos)
            continue;
        std::string k = l.substr(0, q), v = l.substr(q + 1);
        if (k == "Disc")
            isoPath = v;
#ifdef KFA
        else if (k == "DiscI")
            paths[0] = v;
        else if (k == "DiscIEnglish")
            paths[1] = v;
        else if (k == "DiscII")
            others[0] = v;
        else if (k == "DiscIIEnglish")
            others[1] = v;
        else if (k == "Language")
            wantEnglish = v != "Japanese";
#else
        else if (k == "Workbook")
            workbook = v;
        else if (k == "Language")
            wantEnglish = v != "Japanese";
#endif
        else if (k == "Game")
            gameNo = std::max(1, std::min(3, atoi(v.c_str())));
        else if (k == "Fullscreen")
            full = atoi(v.c_str()) != 0;
        else if (k == "Smoothing")
            smooth = atoi(v.c_str()) != 0;
        else if (k == "Resolution")
            native = v != "Original";
        else if (k == "CustomPictures")
            customPics = atoi(v.c_str()) != 0;
        else if (k == "Font")
            modern = v != "Original";
        else if (k == "MusicVolume")
            snd.music = SDL_clamp(atoi(v.c_str()), 0, 100) / 100.f;
        else if (k == "EffectsVolume")
            snd.effects = SDL_clamp(atoi(v.c_str()), 0, 100) / 100.f;
    }
}
static void saveIni() {
    if (FILE *f = open_utf8(base + "settings.ini", true)) {
#ifdef KFA
        const std::string *a = gameNo == 2 ? others : paths, *b = gameNo == 2 ? paths : others;
        fprintf(f,
                "Game=%d\r\nLanguage=%s\r\nFullscreen=%d\r\nSmoothing=%d\r\nMusicVolume=%d\r\nEffectsVolume=%"
                "d\r\nDiscI=%s\r\nDiscIEnglish=%s\r\nDiscII=%s\r\nDiscIIEnglish=%s\r\nResolution=%s\r\nFont=%"
                "s\r\nCustomPictures=%d\r\n",
                gameNo, wantEnglish ? "English" : "Japanese", full, smooth, (int)(snd.music * 100 + .5f),
                (int)(snd.effects * 100 + .5f), a[0].c_str(), a[1].c_str(), b[0].c_str(), b[1].c_str(),
                native ? "Native" : "Original", modern ? "Modern" : "Original", customPics);
        fclose(f);
#else
        fprintf(f,
                "Disc=%s\r\nWorkbook=%s\r\nLanguage=%s\r\nGame=%d\r\nFullscreen=%d\r\nSmoothing=%d\r\n"
                "MusicVolume=%d\r\nEffectsVolume=%d\r\nResolution=%s\r\nFont=%s\r\nCustomPictures=%d\r\n",
                isoPath.c_str(), workbook.c_str(), wantEnglish ? "English" : "Japanese", gameNo, full, smooth,
                (int)(snd.music * 100 + .5f), (int)(snd.effects * 100 + .5f), native ? "Native" : "Original",
                modern ? "Modern" : "Original", customPics);
        fclose(f);
#endif
    }
}
#ifdef KFA
static bool isEnglish(Disc &d, const Keys &k) {
    Bytes b, h(0x130), t;
    const char *n = "/PSP_GAME/USRDIR/GameData/01_UmdTitle/main.dat";
    d.part(n, 0, 0x130, b);
    decrypt(k, &b[16], 0x120, &h[16]);
    uint32_t e = rd32(&h[0x58]), a = rd32(&h[0x5c]);
    if (a >= e || e - a > 1 << 24 || !d.part(n, a, e - a, b))
        return false;
    t.resize(b.size());
    decrypt(k, b.data(), b.size(), t.data());
    uint32_t c = rd32(&t[0x10]) - a;
    if (c + 32 > t.size())
        return false;
    for (int i = 0; i < 26 && t[c + i]; i++)
        if (t[c + i] & 0x80)
            return false;
    return true;
}
static bool tryDisc(const std::string &p) {
    Bytes b, h(0x130);
    if (p.empty() || !disc.open(p))
        return false;
    if (!disc.part("/PSP_GAME/USRDIR/GameData/01_UmdTitle/main.dat", 0, 0x130, b) ||
        !disc.has("/PSP_GAME/USRDIR/Bnd/AdvSys.bnd") || !find_keys(disc, keys))
        return false;
    decrypt(keys, &b[16], 0x120, &h[16]);
    bool second = !memcmp(&h[0x34], "ULJS00076", 9);
    bool en = isEnglish(disc, keys);
    if (second != (gameNo == 2)) {
        if (others[en].empty())
            others[en] = p;
        return false;
    }
    if (paths[en].empty() || p == paths[en])
        paths[en] = p;
    isoPath = p;
    return true;
}
#else
static bool tryDisc(const std::string &p) {
    Bytes b;
    if (p.empty() || !disc.open(p))
        return false;
    if (!disc.read("/PSP_GAME/USRDIR/Bnd/AdvSys.bnd", b))
        return false;
    b.clear();
    if (!disc.read("/PSP_GAME/USRDIR/GameData/01_UmdTitle/UmdGame02.adv", b))
        return false;
    if (!find_keys(disc, keys))
        return false;
    isoPath = p;
    return true;
}
#endif
#ifdef KFA
static void swapPaths() { // paths = the discs of the game being played, others = those of the other game
    gameNo = 3 - gameNo;
    for (int i = 0; i < 2; i++)
        std::swap(paths[i], others[i]);
}
static bool openOther() { // only the other game's disc is there: play that one
    if (others[0].empty() && others[1].empty())
        return false;
    swapPaths();
    if (tryDisc(!paths[wantEnglish].empty() ? paths[wantEnglish] : paths[!wantEnglish]))
        return true;
    swapPaths();
    return false;
}
#else
static bool openOther() {
    return false;
}
#endif
struct Hunt {
    int depth;
    bool found;
};
static SDL_EnumerationResult SDLCALL look(void *u, const char *dir, const char *name) {
    Hunt *h = (Hunt *)u;
    std::string p = std::string(dir) + name;
    SDL_PathInfo i;
    if (!SDL_GetPathInfo(p.c_str(), &i))
        return SDL_ENUM_CONTINUE;
    if (i.type == SDL_PATHTYPE_FILE) {
        size_t n = p.size();
        if (n > 4 && !SDL_strcasecmp(p.c_str() + n - 4, ".iso") && tryDisc(p)) {
#ifdef KFA
            if (paths[0].empty() || paths[1].empty() || others[0].empty() || others[1].empty())
                return SDL_ENUM_CONTINUE;
#endif
            h->found = true;
            return SDL_ENUM_SUCCESS;
        }
    } else if (i.type == SDL_PATHTYPE_DIRECTORY && h->depth > 0) {
        h->depth--;
        SDL_EnumerateDirectory((p + "/").c_str(), look, h);
        h->depth++;
        if (h->found)
            return SDL_ENUM_SUCCESS;
    }
    return SDL_ENUM_CONTINUE;
}
#ifdef KFA
static bool findDisc() { // remembered places first, then this folder and the one above
    for (auto &p : paths)
        if (!p.empty()) {
            std::string q = p;
            p.clear();
            if (!tryDisc(q) && p.empty())
                p.clear();
        }
    for (auto &p : others)
        if (!p.empty()) {
            SDL_PathInfo i;
            if (!SDL_GetPathInfo(p.c_str(), &i))
                p.clear();
        }
    if (paths[0].empty() || paths[1].empty() || (others[0].empty() && others[1].empty())) {
        Hunt h{1, false};
        SDL_EnumerateDirectory(base.c_str(), look, &h);
        std::string up = base;
        while (!up.empty() && (up.back() == '\\' || up.back() == '/'))
            up.pop_back();
        size_t q = up.find_last_of("\\/");
        if (!h.found && q != std::string::npos) {
            up = up.substr(0, q + 1);
            h.depth = 1;
            SDL_EnumerateDirectory(up.c_str(), look, &h);
        }
    }
    std::string &p = !paths[wantEnglish].empty() ? paths[wantEnglish] : paths[!wantEnglish];
    if (p.empty())
        return false;
    wantEnglish = &p == &paths[1];
    return tryDisc(std::string(p));
}
#else
static bool findDisc() {
    if (tryDisc(isoPath))
        return true;
    Hunt h{1, false};
    SDL_EnumerateDirectory(base.c_str(), look, &h);
    if (h.found)
        return true;
    std::string up = base;
    while (!up.empty() && (up.back() == '\\' || up.back() == '/'))
        up.pop_back();
    size_t q = up.find_last_of("\\/");
    if (q != std::string::npos) {
        up = up.substr(0, q + 1);
        h.depth = 1;
        SDL_EnumerateDirectory(up.c_str(), look, &h);
    }
    return h.found;
}
#endif
#ifdef KFA
static bool wantReport = false;
// F12: picture, saved position and a short text in the folder "reports", to send along with a bug report
static void writeReport(KField &g, SDL_Surface *s) {
    char d[40];
    time_t t = time(nullptr);
    strftime(d, 40, "%Y-%m-%d %H%M%S", localtime(&t));
    std::string p = base + "reports";
    SDL_CreateDirectory(p.c_str());
    p += std::string("/") + d;
    SDL_CreateDirectory(p.c_str());
    if (s) {
        SDL_SavePNG(s, (p + "/picture.png").c_str());
        SDL_DestroySurface(s);
    }
    Bytes b = g.pack();
    if (FILE *f = open_utf8(p + "/position.sav", true)) {
        fwrite(b.data(), 1, b.size(), f);
        fclose(f);
    }
    if (FILE *f = open_utf8(p + "/report.txt", true)) {
        fprintf(f, "Verdite Additional %s\nAdditional %s, %s\n%s", VERSION, gameNo == 2 ? "II" : "I",
                wantEnglish ? "English" : "Japanese", g.report().c_str());
        fclose(f);
    }
}
#endif
static std::atomic<int> picked{0};
static std::string pickedPath;
static void SDLCALL onPick(void *, const char *const *f, int) {
    if (f && *f) {
        pickedPath = *f;
        picked = 1;
    } else
        picked = 2;
}
static void SDLCALL onAudio(void *, SDL_AudioStream *st, int need, int) {
    static float b[4096];
    while (need > 0) {
        int n = SDL_min(need / 8 + 1, 2048);
        snd.mix(b, n);
        SDL_PutAudioStreamData(st, b, n * 8);
        need -= n * 8;
    }
}
int main(int argc, char **argv) {
    const char *bp = SDL_GetBasePath();
    base = bp ? bp : "";
    loadIni();
#ifdef KFA
    gameNo = gameNo == 2 ? 2 : 1;
    if (gameNo == 2)
        for (int i = 0; i < 2; i++)
            std::swap(paths[i], others[i]);
#endif

    SDL_SetAppMetadata(NAME, VERSION, "verdite-additional");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NAME, SDL_GetError(), nullptr);
        return 1;
    }
    SDL_Window *w = nullptr;
    SDL_Renderer *r = nullptr;
    if (!SDL_CreateWindowAndRenderer(NAME, 1440, 816, SDL_WINDOW_RESIZABLE | (full ? SDL_WINDOW_FULLSCREEN : 0), &w,
                                     &r)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NAME, SDL_GetError(), nullptr);
        return 1;
    }
    SDL_SetRenderVSync(r, 1);
    const char *kind = SDL_GetRendererName(r); // without a graphics card only the original resolution works
    bool card = kind && strcmp(kind, "software");
    if (!full) {
        SDL_Rect u;
        if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(w), &u)) {
            float s = SDL_min(1.f, SDL_min(u.w * .95f / 1440, u.h * .9f / 816));
            if (s < 1) {
                SDL_SetWindowSize(w, (int)(1440 * s), (int)(816 * s));
                SDL_SetWindowPosition(w, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
            }
        }
    }
    face.load(base + "fonts/BIZUDMincho-Regular.ttf"); // without it the game's own letters stay
    face.loadLatin(base + "fonts/BIZUDPMincho-Latin.ttf");
    if (argc > 1 && argv[1][0] != '-')
        tryDisc(argv[1]);
#ifdef KFA
    isoPath.clear();
#endif
    while (!disc.f || isoPath.empty() || !find_keys(disc, keys)) {
        if (findDisc() || openOther())
            break;
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, NAME, ASK, w);
        static const SDL_DialogFileFilter ff[] = {{"PSP disc image", "iso"}};
        picked = 0;
        SDL_ShowOpenFileDialog(onPick, nullptr, w, ff, 1, nullptr, false);
        while (!picked) {
            SDL_Event e;
            SDL_WaitEventTimeout(&e, 50);
        }
        if (picked == 2)
            return 0;
        if (tryDisc(pickedPath) || openOther())
            break;
        isoPath.clear();
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NAME, WRONG, w);
    }
#ifdef KFA
    std::string err;
    auto begin = [&] {
        game.saveDir = base + (gameNo == 2 ? "saves II" : "saves");
        SDL_CreateDirectory(game.saveDir.c_str());
        SDL_CreateDirectory((base + "saves").c_str());
        game.clearFile = base + "saves/clear.sav";
        SDL_SetWindowTitle(w, gameNo == 2 ? "Verdite Additional - King's Field Additional II"
                                          : "Verdite Additional - King's Field Additional I");
        return game.start(disc, snd, keys, "/PSP_GAME/USRDIR/GameData/01_UmdTitle/main.dat", err);
    };
    int saving = -1, went = -1; // the picture being saved (-1 = none), and how the last time went
    auto swapGame = [&] {
        saving = went = -1;
        swapPaths();
        std::string p = !paths[wantEnglish].empty() ? paths[wantEnglish] : paths[!wantEnglish];
        return tryDisc(p) && begin();
    };
    if (!begin()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NAME, err.c_str(), w);
        return 1;
    }
    if (!others[0].empty() || !others[1].empty()) {
        game.games = {"King's Field Additional I", "King's Field Additional II"};
        game.openScreen(5);
        if (gameNo == 2)
            game.pickSave(1);
    }
    auto swapLanguage = [&] {
        std::string &p = paths[!wantEnglish];
        static Disc spare[2];
        static int at = 0;
        std::string e;
        if (!p.empty() && game.swapReady() && spare[at].open(p) && game.swapDisc(spare[at], e)) {
            at ^= 1;
            wantEnglish = !wantEnglish;
            saveIni();
        }
    };
#else
    game.saveDir = base + "saves";
    if (gameNo != 2)
        game.saveDir += "/game" + std::to_string(gameNo);
    SDL_CreateDirectory(game.saveDir.c_str());
    std::string err;
    char gn[80];
    SDL_snprintf(gn, 80, "/PSP_GAME/USRDIR/GameData/01_UmdTitle/UmdGame%02d.adv", gameNo);
    if (!game.start(disc, snd, keys, gn, err)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NAME, err.c_str(), w);
        return 1;
    }
    if (gameNo != 2)
        SDL_SetWindowTitle(w, "Adventure Player");
#endif
#ifndef KFA
    if (gameNo == 2)
        SDL_SetWindowTitle(w, "Echo Night #1");
    // The English text comes from the translation workbook. It is read again at every change to English.
    auto findWorkbook = [&] {
        SDL_PathInfo i;
        std::vector<std::string> v{workbook};
        for (const char *d : {"", "../", "../workbooks/", "../../workbooks/"})
            for (const char *n : {"Echo_Night_Retranslation_v2.ods", "Echo_Night_Retranslation.ods"})
                v.push_back(base + d + n);
        for (auto &p : v)
            if (!p.empty() && SDL_GetPathInfo(p.c_str(), &i) && i.type == SDL_PATHTYPE_FILE)
                return p;
        return std::string();
    };
    auto language = [&](bool english) {
        static Translation t;
        std::string p = gameNo == 2 && english ? findWorkbook() : "", e;
        if (!p.empty() && !t.load(p, e)) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NAME, (e + "\n" + p).c_str(), w);
            p.clear();
        }
        game.setEnglish(p.empty() ? nullptr : &t);
    };
    language(wantEnglish);
#endif
    saveIni();
    SDL_Texture *t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, 480, 272);
    SDL_SetTextureScaleMode(t, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
    SDL_AudioSpec sp = {SDL_AUDIO_F32, 2, 44100};
    SDL_AudioStream *au = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, onAudio, nullptr);
    if (au)
        SDL_ResumeAudioStreamDevice(au);
    SDL_Gamepad *pad = nullptr;
    bool run = true, mouse = true;
    float mx = -1, my = -1;
    Input in;
    Uint64 last = SDL_GetTicksNS();
    double due = 0;
    const double T = 1e9 / 60;

    pictures.scan(base + "pictures/custom");
    auto custom = [&] { return native && card && customPics && pictures.count(); };
#ifndef KFA
    int saving = -1, went = -1;
#endif
    std::set<uint64_t> saved;
    auto folder = [&] {
#ifdef KFA
        return base + "pictures/original/Additional " + (gameNo == 2 ? "II" : "I");
#else
        return base + "pictures/original/Echo Night";
#endif
    };
    auto sharp = [&] { return native && card && modern && face.ok(); };
    auto volume = [](float &v, int d) { v = SDL_clamp(SDL_roundf(v * 10) + d, 0.f, 10.f) / 10; };
    Gpu gpu;
    gpu.r = r;
    auto percent = [](float v) { return std::to_string((int)(v * 100 + .5f)); };
    game.options = {
        {"Music Volume", [&] { return percent(snd.music); }, [&](int d) { volume(snd.music, d); }},
        {"Effects Volume", [&] { return percent(snd.effects); }, [&](int d) { volume(snd.effects, d); }},
#ifdef KFA
        {"Language", [&] { return std::string(wantEnglish ? "English" : "Japanese"); }, [&](int) { swapLanguage(); }},
#else
        {"Language", [&] { return std::string(game.translated() ? "English" : "Japanese"); },
         [&](int) {
             wantEnglish = !game.translated();
             language(wantEnglish);
         }},
#endif
        {"Full Screen", [&] { return std::string(full ? "On" : "Off"); },
         [&](int) {
             full = !full;
             SDL_SetWindowFullscreen(w, full);
         }},
        {"Resolution", [&] { return std::string(native && card ? "Native" : "Original"); },
         [&](int) { native = !native; }},
        // at the original resolution there is no room for the sharp letters
        {"Font", [&] { return std::string(sharp() ? "Modern" : "Original"); },
         [&](int) {
             modern = !sharp();
             native = native || modern;
         }},
        {"Smooth Scaling", [&] { return std::string(smooth ? "On" : "Off"); },
         [&](int) {
             smooth = !smooth;
             SDL_SetTextureScaleMode(t, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
         }},
        // every change looks into the folder again
        {"Custom Pictures",
         [&] {
             return std::string(custom() ? "On" : pictures.count() || !customPics ? "Off" : "None");
         },
         [&](int) {
             customPics = !custom();
             if (customPics)
                 pictures.scan(base + "pictures/custom");
             if (pictures.count())
                 native = native || customPics;
             gpu.forget();
         }},
        {"Export Pictures",
         [&] {
             return saving >= 0 ? std::to_string(saving * 100 / game.pictureCount()) + "%"
                                : std::string(went < 0 ? "Start"
                                              : went   ? "Done"
                                                       : "Failed");
         },
         [&](int) {
             if (saving >= 0)
                 return;
             saving = 0;
             went = 1;
             saved.clear();
             SDL_CreateDirectory((base + "pictures/custom").c_str());
             SDL_CreateDirectory(folder().c_str());
         }}};
    SDL_SetEventEnabled(SDL_EVENT_TEXT_INPUT, false);
    auto show = [&] {
        int ow, oh;
        SDL_GetCurrentRenderOutputSize(r, &ow, &oh);
        float s = SDL_min(ow / 480.f, oh / 272.f);
        SDL_FRect d = {SDL_floorf((ow - 480 * s) / 2), SDL_floorf((oh - 272 * s) / 2), 480 * s, 272 * s};
        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        SDL_RenderClear(r);
        if (native && card) {
            gpu.smooth = smooth;
            gpu.custom = custom() ? &pictures : nullptr;
            gpu.draw(*game.out, d);
        } else
            SDL_RenderTexture(r, t, nullptr, &d);
    };
#ifdef KFA
    int noteLeft = 0;
#endif
    int smoke = argc > 1 && !strcmp(argv[argc - 1], "-smoke") ? 600 : 0;
    while (run) {
        SDL_Event e;
        static Uint64 moved = 0; // when the mouse was moved last
        while (SDL_PollEvent(&e)) {
            SDL_ConvertEventToRenderCoordinates(r, &e);
            auto at = [&](float x, float y) {
                int ow, oh;
                SDL_GetCurrentRenderOutputSize(r, &ow, &oh);
                float s = SDL_min(ow / 480.f, oh / 272.f);
                mx = (x - (ow - 480 * s) / 2) / s;
                my = (y - (oh - 272 * s) / 2) / s;
            };
            switch (e.type) {
                case SDL_EVENT_RENDER_DEVICE_RESET:
                case SDL_EVENT_RENDER_TARGETS_RESET:
                    gpu.forget();
                    break;
                case SDL_EVENT_QUIT:
                    run = false;
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    mouse = true;
                    moved = SDL_GetTicks();
                    at(e.motion.x, e.motion.y);
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    mouse = true;
                    at(e.button.x, e.button.y);
                    if (e.button.button == SDL_BUTTON_LEFT)
                        in.click = true;
                    if (e.button.button == SDL_BUTTON_RIGHT)
                        in.back = true;
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    in.wheel += e.wheel.y > 0 ? 1 : e.wheel.y < 0 ? -1 : 0;
                    break;
                case SDL_EVENT_KEY_DOWN: {
                    SDL_Keycode k = e.key.key;
                    if (k == SDLK_F11 || (k == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
                        if (!e.key.repeat) {
                            full = !full;
                            SDL_SetWindowFullscreen(w, full);
                            saveIni();
                        }
                        break;
                    }
                    if (k == SDLK_F1 && !e.key.repeat) {
#ifdef KFA
                        if (game.idle() || (game.reading() && !game.uiMode()))
#else
                        if (!game.uiMode())
#endif
                            game.openScreen(4);
                        break;
                    }
#ifdef KFA
                    if (k == SDLK_F2 && !e.key.repeat) {
                        swapLanguage();
                        break;
                    }
                    if (k == SDLK_F12 && !e.key.repeat) {
                        wantReport = true;
                        break;
                    }
#endif
#ifndef KFA
                    if (k == SDLK_F2 && !e.key.repeat) {
                        wantEnglish = !game.translated();
                        language(wantEnglish);
                        break;
                    }
#endif
                    if (k == SDLK_F5 && !e.key.repeat) {
                        if (game.idle())
                            game.openSaves(true);
                        break;
                    }
                    if (k == SDLK_F9 && !e.key.repeat) {
                        if (!game.uiMode())
                            game.openSaves(false);
                        break;
                    }
                    bool m = true;
                    if (k == SDLK_UP || k == SDLK_W)
                        in.up = true;
                    else if (k == SDLK_DOWN || k == SDLK_S)
                        in.down = true;
                    else if (k == SDLK_LEFT || k == SDLK_A)
                        in.left = true;
                    else if (k == SDLK_RIGHT || k == SDLK_D)
                        in.right = true;
                    else if (e.key.repeat)
                        m = false;
                    else if (k == SDLK_RETURN || k == SDLK_SPACE || k == SDLK_Z)
                        in.ok = true;
                    else if (k == SDLK_ESCAPE || k == SDLK_X || k == SDLK_BACKSPACE)
                        in.back = true;
#ifndef KFA
                    else if (k == SDLK_TAB || k == SDLK_I)
                        in.items = true;
#else
                    else if (k == SDLK_E)
                        in.ok = true;
                    else if (k == SDLK_TAB || k == SDLK_I)
                        in.tabR = true;
                    else if (k == SDLK_C || k == SDLK_LCTRL)
                        in.attack = true;
                    else if (k == SDLK_V)
                        in.magic = true;
                    else if (k == SDLK_M)
                        in.map = true;
#endif
                    else if (k == SDLK_Q)
                        in.tabL = true;
                    else if (k == SDLK_E)
                        in.tabR = true;
                    else
                        m = false;
                    if (m)
                        mouse = false;
                    break;
                }
                case SDL_EVENT_GAMEPAD_ADDED:
                    if (!pad)
                        pad = SDL_OpenGamepad(e.gdevice.which);
                    break;
                case SDL_EVENT_GAMEPAD_REMOVED:
                    if (pad && e.gdevice.which == SDL_GetGamepadID(pad)) {
                        SDL_CloseGamepad(pad);
                        pad = nullptr;
                    }
                    break;
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
                    mouse = false;
                    switch (e.gbutton.button) {
                        case SDL_GAMEPAD_BUTTON_DPAD_UP:
                            in.up = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
                            in.down = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
                            in.left = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
                            in.right = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_SOUTH:
                            in.ok = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_EAST:
                            in.back = true;
                            break;
#ifdef KFA
                        case SDL_GAMEPAD_BUTTON_WEST:
                            in.attack = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_NORTH:
                            in.magic = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_START:
                            in.map = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_BACK:
                            if (game.idle())
                                game.openSaves(true);
                            break;
#else
                        case SDL_GAMEPAD_BUTTON_WEST:
                        case SDL_GAMEPAD_BUTTON_NORTH:
                            in.items = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_START:
                            if (game.idle())
                                game.openSaves(true);
                            break;
                        case SDL_GAMEPAD_BUTTON_BACK:
                            if (!game.uiMode())
                                game.openSaves(false);
                            break;
#endif
                        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
                            in.tabL = true;
                            break;
                        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
                            in.tabR = true;
                            break;
                    }
                    break;
                }
            }
        }
        if (pad) {
            auto ax = [&](SDL_GamepadAxis a) {
                float v = SDL_GetGamepadAxis(pad, a) / 32767.f;
                return SDL_fabsf(v) < .2f ? 0.f : v;
            };
            in.sx = ax(SDL_GAMEPAD_AXIS_LEFTX);
            in.sy = ax(SDL_GAMEPAD_AXIS_LEFTY);
            if (in.sx || in.sy)
                mouse = false;
        }
        Uint64 now = SDL_GetTicksNS();
        due += (double)(now - last);
        last = now;
        if (due > T * 6)
            due = T * 6;
        bool stepped = false;
        while (due >= T * .5) {
            in.mouse = mouse;
            in.mx = mx;
            in.my = my;
            game.step(in);
#ifdef KFA
            if (game.chosen >= 0) {
                int c = game.chosen;
                game.chosen = -1;
                if (c + 1 != gameNo) {
                    if (!swapGame()) {
                        swapGame();
                        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NAME, "The other disc could not be opened.", w);
                    }
                    saveIni();
                }
            }
#endif
            static int ui = 0;
            if (ui == 4 && game.uiMode() != 4)
                saveIni(); // the settings were left
            ui = game.uiMode();
            float a = in.sx, b = in.sy;
            in = Input();
            in.sx = a;
            in.sy = b;
            due -= T;
            stepped = true;
        }
        if (stepped) {
            int ow, oh;
            SDL_GetCurrentRenderOutputSize(r, &ow, &oh);
            game.zoom = native && card ? SDL_max(1.f, SDL_min(ow / 480.f, oh / 272.f)) : 1.f;
            TypeFace *use = sharp() ? &face : nullptr;
#ifndef KFA
            static bool begun = false;
            const bool anew = begun && use != game.face && game.translated();
            begun = true;
            game.face = use;
            if (anew)
                language(true); // the lines are broken anew for the other letters
#endif
            game.face = use;
            for (Uint64 from = SDL_GetTicksNS(); saving >= 0 && SDL_GetTicksNS() - from < 10000000;) {
                std::string name;
                ImagePtr m = game.pictureAt(saving, name);
                if (m && saved.insert(picture_number(*m)).second && !Pictures::save(*m, folder(), name))
                    went = 0;
                if (++saving >= game.pictureCount())
                    saving = -1;
            }
#ifdef KFA
            if (custom()) { // the pictures of this area are read before they are needed
                static int area = -1, next = 0;
                int now = game.blockNo() + gameNo * 1000;
                if (now != area)
                    next = 0;
                area = now;
                std::string name;
                if (next < 100)
                    if (ImagePtr m = game.pictureAt(6 + game.blockNo() * 100 + next++, name))
                        pictures.ahead(*m);
            }
#endif
            game.draw();
#ifdef KFA
            if (wantReport) {
                wantReport = false;
                if (!native || !card)
                    SDL_UpdateTexture(t, nullptr, game.out->pixels().data(), 480 * 4);
                show();
                SDL_Surface *s = SDL_RenderReadPixels(r, nullptr);
                writeReport(game, s);
                noteLeft = 90;
            }
            if (noteLeft > 0) {
                noteLeft--;
                game.note2("Report saved");
            }
#endif
            if (!native || !card)
                SDL_UpdateTexture(t, nullptr, game.out->pixels().data(), 480 * 4);
            bool hide = !mouse || (game.pointer() && mx >= 0 && my >= 0);
#ifdef KFA
            hide = hide || (game.exploring() && SDL_GetTicks() - moved > 1500);
#endif
            if (hide == SDL_CursorVisible()) {
                if (hide)
                    SDL_HideCursor();
                else
                    SDL_ShowCursor();
            }
        }
        show();
        SDL_RenderPresent(r);
        if (SDL_GetWindowFlags(w) & SDL_WINDOW_MINIMIZED)
            SDL_Delay(15);
        if (smoke && --smoke == 0)
            run = false;
    }
    saveIni();
    if (au)
        SDL_DestroyAudioStream(au);
    SDL_Quit();
    return 0;
}
