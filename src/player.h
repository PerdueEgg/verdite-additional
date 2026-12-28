// The game itself: runs scenes and their scripts and draws the 480 x 272 picture.
#pragma once
#include "data.h"
#include "sound.h"
#include "translation.h"
#include "draw.h"
#include "font.h"
#include <functional>
#include <set>
struct Input {
    float mx = -1, my = -1;
    bool mouse = false, click = false, back = false, up = false, down = false, left = false, right = false, ok = false,
         items = false, tabL = false, tabR = false, menu = false, attack = false, magic = false, map = false;
    int wheel = 0;
    float sx = 0, sy = 0;
};
struct Player {
    static const int W = 480, H = 272;
    Game g;
    Disc *disc = nullptr;
    Sound *snd = nullptr;
    std::string saveDir = "saves";
    ShotPtr out;              // the finished picture
    TypeFace *face = nullptr; // sharp lettering, or null for the game's own
    float zoom = 1;           // points of the window for one of the game's
    virtual ~Player() {}
    virtual bool start(Disc &d, Sound &s, const Keys &k, const std::string &game, std::string &err);
    virtual void step(const Input &in); // one sixtieth of a second
    virtual void draw();
    bool save(int slot), load(int slot);
    std::string slotName(int slot);
    std::string saveFile(int slot) const;
    virtual Bytes pack() const;
    virtual bool unpack(const Bytes &);
    virtual void reset();
    void jump(int s) {
        go(s, 0, 0, 0, true);
        block = NONE;
    }
    virtual bool pointer() const {
        return idle() && !itemList && (pending >= 0 || g.scenes[scene].direct || g.scenes[scene].full) &&
               regionAt(cx, cy) >= 0;
    }
    // for tests
    virtual std::vector<Input> choices();
    struct Plan {
        int cmd, item, region;
    };
    std::vector<Plan> plans() const;
    void act(const Plan &);
    virtual bool idle() const;
    int sceneId() const { return scene; }
    std::vector<int> vars;
    long unknown = 0, errors = 0;
    std::string lastError;
    std::set<int> seen;
    void setEnglish(const Translation *t); // null = back to Japanese; works at any time
    bool translated() const { return english_; }
    void openSaves(bool toSave) {
        saveUi = toSave ? 1 : 2;
        saveSel = 0;
        sure = -1;
        fromMenu = true;
    }
    struct Option {
        std::string name;
        std::function<std::string()> value;
        std::function<void(int)> change;
    };
    std::vector<Option> options;
    void openScreen(int kind) {
        saveUi = kind;
        saveSel = 0;
        sure = -1;
        fromMenu = true;
    }
    int rowHeight() const { return saveUi == 4 ? std::min(24, 192 / std::max(1, (int)options.size())) : 24; }
    // the pictures of the game, one after another; the first ones belong to frames and buttons
    virtual int pictureCount() const { return 6 + (int)g.scenes.size(); }
    virtual ImagePtr pictureAt(int i, std::string &name);
    int uiMode() const { return saveUi; }
    virtual std::string state() const {
        char b[300];
        snprintf(b, 300,
                 "scene %d block %d run %d%c pc %d queue %zu stack %zu ui %d fx %d pending %d item %d list %d folder "
                 "%d tab %d timer %.2f full %d direct %d",
                 scene, block, run.ev, run.global ? 71 : 108, run.pc, queue.size(), stack.size(), saveUi, fx, pending,
                 pendItem, (int)itemList, folder, tab, timer, g.scenes[scene].full, g.scenes[scene].direct);
        return b;
    }

  protected:
    struct Words { // everything the player can read
        std::vector<std::string> texts, cmds, items, folders;
        std::string tabs[3];
        std::vector<std::vector<std::string>> sceneTexts, sceneCmds;
    };
    Words original;
    std::map<int, std::string> places; // names for the ship's maps, by the scene a spot leads to
    std::string spot(int region) const;
    bool english_ = false;
    Words words() const;
    void setWords(const Words &w);
    struct Run {
        int ev = -1;
        bool global = false;
        int pc = 0;
    }; // an event being carried out
    struct Level {
        int scene;
        Run run;
        std::vector<Run> queue;
        std::vector<int> local;
    };
    int scene = -1;
    Run run;
    std::vector<Run> queue;
    std::vector<Level> stack;
    std::vector<int> local;
    std::set<int> gone;
    int tmp[256] = {};
    const Event *event(const Run &r) const;
    int get(int v) const;
    void set(int v, int x);
    int val(const uint8_t *p) const;
    void place();
    virtual void music(int id, int v, int outMs, int inMs);
    bool exec();
    void enter(int s, bool events);
    bool fire(int cmd, int region, int item);
    void go(int s, int fx, int ms, uint32_t col, bool fresh);
    std::string text(int id) const;
    enum { NONE, WAITING, TEXT, DIALOG, MOVE, FADE };
    int block = NONE;
    double timer = 0;
    struct Line {
        std::string s;
        int target = 0, attr = 0;
        int id = 0, cols = 18;
        bool wait = false, skip = false;
        float speed = 0.25f, pos = 0;
        int ms = 0;
        int stage = 0;
        float alpha = 1;
    };
    Line shown[2];
    bool has[2] = {false, false};
    int active = 0;
    struct Ask {
        int var, n, sel, pos;
        std::string q;
        std::vector<std::string> a;
        uint32_t w;
        uint64_t t;
        bool cancel, back, frame;
        Rect box;
        int rowY;
    } ask;
    ShotPtr before, plain;
    void remember(const ShotPtr &p);
    int fx = 0;
    double fxT = 0, fxMs = 0;
    uint32_t fxCol = 0;
    float veil = 0;
    uint32_t veilCol = 0;
    float veilTo = 0, veilStep = 0;
    bool veilPic = false;
    int flashes = 0;
    int shake = 0, shakeW = 0, shakeT = 0, shakeMs = 0;
    int tab = 0, row = 0, top = 0, folder = -1, pending = -1, pendItem = -1;
    bool itemList = false;
    int itemRow = 0, itemTop = 0;
    float cx = 168, cy = 98;
    int focus = 0;
    long frame = 0;
    int idleScene = -1;
    int saveUi = 0, saveSel = 0, sure = -1;
    bool fromMenu = false;
    std::string note;
    int noteT = 0;
    struct Entry {
        int kind;
        int id;
        std::string name;
    };
    std::vector<Entry> list() const;
    std::vector<int> bag() const;
    void choose(const Entry &e);
    virtual const Command *command(int id) const;
    int regionAt(float x, float y) const;
    bool valid(int r) const;
    void useRegion(int r);
    virtual void sound(int which);
    Image tex[4], icon;
    Bytes fontIx[2];
    Image fontTex[2];
    Bytes ccm;
    std::vector<uint32_t> plt;
    struct Spr {
        int x, y, w, h, t;
    };
    std::map<std::string, Spr> spr;
    struct Pos {
        int x, y;
        std::string s;
        int nx, ny;
    };
    std::map<std::string, Pos> pos;
    std::map<int, ImagePtr> pics;
    ImagePtr picture(int s);
    Shot cv; // the picture in the making
    ShotPtr finished() const { return std::make_shared<Shot>(cv); }
    void place(const ShotPtr &p, float a = 1, float dx = 0, float dy = 0, float l = 0, float t = 0, float r = W,
               float b = H);
    std::map<int, ImagePtr> shapes;
    ImagePtr shape(int code); // a letter of the game's own font; from 0x10000 the small pictures
    void blit(ImagePtr m, int sx, int sy, int w, int h, float dx, float dy, float a = 1);
    void put(const char *name, float a = 1);
    void sprite(const char *n, int x, int y, float a = 1);
    void fill(int x, int y, int w, int h, uint32_t c, float a);
    int width(const std::string &s, bool own = false) const; // own: with the game's own letters
    int say(const std::string &s, int x, int y, uint32_t col, float a = 1, int limit = 1 << 30, int wrap = 99,
            int lineH = 18, bool shadow = true);
    void center(const std::string &s, int x, int y, uint32_t col, float a = 1);
    // a name in a space of w pixels: a longer one is cut, or moves along when it is chosen
    void label(const std::string &s, int x, int y, int w, uint32_t col, float a, bool chosen, bool middle = true);
    int letter(int code) const; // width
    float advance(int code) const;
    int8_t inkL[128] = {}, inkW[128] = {};
    int clipL = 0, clipR = W;
    void askTexts();
    void glyph(int code, int x, int y, uint32_t col, float a);
    void sharp(int code, float x, float y, uint32_t col, float a, bool bold, bool shadow);
    void box(int x, int y, int w, int h);
    bool loadSkin(Disc &d, int font, std::string &err);
    bool saveScreen(Input &in);
    virtual void drawSaves();
    int glyphW(int code) const { return code > 255 ? 16 : 8; }
    std::string wrapText(const std::string &, int cols) const;
    int count(const std::string &) const;
    void render();
    void updateText(const Input &);
};
