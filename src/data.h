// Reading the player's own disc: ISO files, the program's keys, .adv games, archives and pictures.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <map>
typedef std::vector<uint8_t> Bytes;
inline uint16_t rd16(const uint8_t *p) {
    return p[0] | p[1] << 8;
}
inline uint32_t rd32(const uint8_t *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}
inline float rdf(const uint8_t *p) {
    uint32_t v = rd32(p);
    float f;
    __builtin_memcpy(&f, &v, 4);
    return f;
}

FILE *open_utf8(const std::string &path, bool write = false);
bool replace_utf8(const std::string &from, const std::string &to);
bool remove_utf8(const std::string &path);
struct Disc {
    FILE *f = nullptr;
    struct Ent {
        uint32_t lba, size;
    };
    std::map<std::string, Ent> files;
    bool open(const std::string &path);
    bool read(const std::string &name, Bytes &out);
    bool part(const std::string &name, uint64_t from, size_t n, Bytes &out);
    bool has(const std::string &n) { return files.count(n) > 0; }
};
struct Keys {
    uint8_t key[16], iv[16];
    bool ok = false;
};
bool find_keys(Disc &d, Keys &k);
void decrypt(const Keys &k, const uint8_t *in, size_t n, uint8_t *out);

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;    // RGBA, red in the low byte
    mutable uint64_t id = 0;     // known to the graphics card by this number; 0 = new or changed
    mutable uint64_t number = 0; // stands for the content, see pictures.h
    bool picture = false;        // from the disc, so there can be a better version of it
    uint32_t at(int x, int y) const { return px[y * w + x]; }
    bool ok() const { return w > 0; }
};
bool gim_decode(const uint8_t *d, size_t n, Image &out, Bytes *indices = nullptr);
bool jpg_decode(const uint8_t *d, size_t n, Image &out);    // also .png
uint64_t picture_number(const Image &m);                    // from size and content
bool bnd_get(const Bytes &d, const char *name, Bytes &out); // by name
bool inflate_raw(const uint8_t *d, size_t n, size_t full, std::string &out);

struct Command {
    std::string name;
    int id, error, mode;
}; // mode 0 at once, 1 item, 2 region, 3 item and region
struct Script {
    const uint8_t *code;
    int n;
};
struct Event {
    uint8_t mask[50];
    int flags, item, cmd;
    Script s;
}; // flags 1 every frame, 2 entering, 4 region, 8 item, 0x10 command
struct Scene {
    int id, rows, cols;
    bool full, direct, rect, selectable;
    uint8_t invalid[50];
    std::vector<Command> cmds;
    std::vector<std::string> texts;
    std::vector<Event> events;
    const uint8_t *jpg;
    uint32_t jpgSize;
};
struct Folder {
    int type, parent, next, first;
    int cmd;
    std::string name;
};
struct Item {
    std::string name;
    bool visible, zero;
    int init;
};
struct Rect {
    int x, y, w, h;
};
struct Group {
    int type, x, y, var, list;
};
struct Game {
    Bytes raw, table;
    std::vector<Bytes> blocks;
    std::string title;
    int start = 0;
    std::vector<Item> items;
    std::vector<Command> cmds;
    std::vector<std::string> texts;
    std::vector<Event> events;
    std::vector<Scene> scenes;
    std::vector<std::vector<int>> tree; // unused
    std::string tabGlobal, tabLocal, itemTab;
    std::vector<Folder> folders;
    int sysSe[9];
    int sysVol[9];
    std::vector<Group> groups;
    std::vector<std::vector<Rect>> rects;
    std::vector<std::vector<int>> textLists;
    Image sub;
    std::map<int, Bytes> se;
    Bytes skin;
    bool load(const Keys &k, const Bytes &file, std::string &err);
};
