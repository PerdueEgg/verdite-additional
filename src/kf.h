// King's Field Additional: the later form of the engine, with scenes built from picture layers.
#pragma once
#include "player.h"
#include "movie.h"
#include <memory>
struct KField : Player {
    bool start(Disc &d, Sound &s, const Keys &k, const std::string &file, std::string &err) override;
    void step(const Input &in) override;
    void draw() override;
    void reset() override;
    Bytes pack() const override;
    bool unpack(const Bytes &) override;
    bool idle() const override;
    bool watching() const { return film.playing(); }
    bool pointer() const override;
    std::vector<Input> choices() override;
    std::string state() const override;
    std::string boxKey() const {
        return block == DIALOG && box2.stage == 1 && !box2.o.empty() ? box2.o[0] + std::to_string(box2.o.size()) : "";
    }
    bool swapDisc(Disc &d, std::string &err);
    bool english = false;
    void jumpTo(int s) {
        frames.clear();
        queue2.clear();
        calls.clear();
        block = NONE;
        change(s, 0, 0, 0);
    }
    int blockNo() const { return blk; }
    int rows() const { return idle() && !direct && menuOn() ? (int)menu().size() : 0; }
    int rowId(int i) const {
        auto m = menu();
        return m[i].idx + page * 10000;
    }
    void pick(int i) { row = i; }
    std::pair<int, int> grid() const {
        const uint8_t *r = record(scene);
        return {rd16(r + 8), rd16(r + 10)};
    }
    int under() const { return calls.empty() ? scene : calls[0].scene; }
    std::string blockTitle(int b);
    int sceneCount() const { return nScenes; }
    struct Option {
        std::string name;
        std::function<std::string()> value;
        std::function<void(int)> change;
    };
    std::vector<Option> options;
    std::vector<std::string> games;
    int chosen = -1;
    std::string clearFile; // settings screen, choice of the game, the finished game's data for Additional II
    void openScreen(int kind) {
        saveUi = kind;
        saveSel = 0;
        sure = -1;
        fromMenu = true;
    }
    void pickSave(int i) { saveSel = i; }
    bool swapReady() const {
        return phase == 2 && frames.empty() && queue2.empty() && block == NONE && !wait && waitLayer < 0 &&
               !film.playing();
    }
    void note2(const std::string &s) {
        for (int y = 250; y < 268; y++)
            for (int x = 8; x < 20 + (int)s.size() * 8; x++)
                out[y * 480 + x] = 0xff000000;
        std::vector<uint32_t> k = cv;
        cv = out;
        words(s, 14, 251, 1, 0xffffffff, 0xff000000);
        out = cv;
        cv = k;
    }
    std::vector<std::string> trail;
    std::string report() const; // for bug reports
    bool reading() const { return block == TEXT; }
    std::map<int, long> skipped;
    bool button = false;
    bool trace = false;

  private:
    // ---- file
    std::string name;
    Keys key;
    uint32_t tabAt = 0, tabEnd = 0;
    struct Block {
        uint32_t size, first, at;
    };
    std::vector<Block> blocks;
    int nScenes = 0;
    int commandOf[2][11] = {};
    bool commandOn[2][11] = {};
    bool buttons(Input &in, int set);
    void say2(int text);
    struct Loaded {
        Bytes b;
        std::map<int, std::shared_ptr<Image>> pics;
        std::map<int, std::pair<uint32_t, uint32_t>> sounds;
        long used = 0;
    };
    mutable std::map<int, Loaded> cache;
    mutable long clock = 0;
    int blk = -1;
    Loaded &load(int b) const;
    const uint8_t *at(uint32_t o, uint32_t n, int b = -1) const;
    std::shared_ptr<Image> pic(int b, int i) const;
    int blockOf(int s) const;
    const uint8_t *record(int s) const;
    enum { W_ = 480 };
    int fxDir = 0, fxDirNext = 0, hudOff = 0;
    std::vector<uint32_t> bare;
    void effectSys(int i);
    void sound(int which);
    const Command *command(int id) const;
    std::map<int, std::pair<uint32_t, uint32_t>> common, songs;
    void music(int id, int v, int outMs, int inMs) override;
    void effect(int id, int vol, int tone, int times, int gap);
    struct Ev {
        uint32_t at;
        int flags, item, cmd, id, n;
        uint32_t code, size;
        const uint8_t *mask;
    };
    std::vector<Ev> eventsAt(uint32_t p) const;
    std::vector<Ev> own, shared;
    std::string ktext(int id) const;
    std::string filled(const std::string &) const;
    // ---- running
    struct Frame {
        uint32_t at, size, pc;
    };
    std::vector<Frame> frames;
    std::vector<Frame> queue2;
    int phase = 0; // 0 arriving, 1 arrived, 2 waiting for the player
    struct El {
        int id, kind, x, y, angle, u, v, w, h, n, frame, loops, done, ms, tick, var, digits, mode, ax, ay;
        uint32_t col, shade, frames;
        bool fx, fy, stop, plus, shadow;
    };
    struct Tween {
        int on, t, dur, ease, wait;
        float x0, y0, x1, y1, sx0, sy0, sx1, sy1, a0, a1;
        uint32_t c0, c1;
        int bits;
    };
    struct Layer {
        int on, def, blk, pic, blend, ax, ay, fx, fy;
        float x, y, sx, sy, angle;
        uint32_t col;
        Tween tw;
        std::vector<El> el;
    };
    Layer lay[64];
    struct Call {
        int scene, phase;
        std::vector<Frame> frames, queue;
        std::vector<int> list;
        std::vector<Layer> lay;
        bool menu;
        int row, page;
    };
    std::vector<Call> calls;
    std::vector<int> cmds2;
    bool direct = false;
    int wait = 0;
    int waitLayer = -1;
    bool status = false;
    int num(bool var, int v) const { return var ? get2(v) : v; }
    int get2(int v) const;
    void set2(int v, int x);
    bool run1();
    void change(int s, int f, int ms, uint32_t col, bool back = false);
    void arrive();
    bool react(int cmd, int region);
    void clearLayer(int i);
    void makeLayer(const uint8_t *p);
    void setFrame(El &e);
    void tick();
    void tick30(Input &in);
    void background();
    struct Win {
        bool on = false, full = false;
        int text = -1, mode = 0, stage = 0, frames = 0;
        bool wait = false;
        float speed = 0, pos = 0, scale = 1;
        std::string s;
    } win;
    void stepText(const Input &);
    struct Box {
        int n = 0, var = -1, sel = 0, stage = 0;
        bool cancel = false, frame = false, dim = false, timed = false;
        float a = 0, x = 0, y = 0, w = 0, h = 0, qy = 0, gap = 3, oy = 0;
        int align = 1, left = 0, result = 0;
        std::string q;
        std::vector<std::string> o;
        std::vector<float> oh;
    } box2;
    void ask2(const uint8_t *p);
    void layout(int yPos, int xPos, bool fixed);
    int optionAt(float x, float y) const;
    struct Row {
        int idx, cmd, page;
        bool folder;
        std::string name;
    };
    const uint8_t *folder(int p) const;
    std::vector<Row> menu() const;
    void moved(int r);
    void showCommand(int idx, bool on);
    void allCommands();
    int page = 0; /* the menu: a tree of pages, and which of its rows are shown */
    bool menuOn() const;
    bool regions() const;
    bool regionOk(int r) const;
    int regionAt2(float x, float y) const;
    void menuBox(float &l, float &t, float &r, float &b) const;
    int menuTop() const;
    struct Mat {
        float a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;
    };
    void quad(const Image *im, int u, int v, int w, int h, const Mat &m, float dx, float dy, float dw, float dh,
              uint32_t col, int blend);
    void skin(int i, float x, float y, float w, float h, uint32_t col = 0xffffffff);
    void words(const std::string &s, float x, float y, float scale, uint32_t col, uint32_t shade, int limit = 1 << 30);
    void wordsAt(const std::string &s, const Mat &m, float x, float y, uint32_t col, uint32_t shade, int blend,
                 int limit = 1 << 30);
    float wide(const std::string &s) const;
    int tall(const std::string &s) const;
    std::string wrap2(const std::string &s, int px) const;
    bool keepSound = false;
    int tipX = 16, tipY = 16;
    uint32_t winInk = 0xffffffff, winShade = 0xff000000;
    Movie film;
    int filmAge = 0;
    struct Pic {
        std::shared_ptr<Image> im;
        long used = 0;
    };
    std::map<std::string, Pic> made;
    void paint();
    void drawSaves() override;
    void screen(Input &in);
    int savesFound();
    void frame2(float x, float y, float w, float h, float a);
    uint32_t skinColor(int o, float a = 1) const;
    Input held;
    bool half = false;
};
