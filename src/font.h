// The sharp lettering: a TrueType font drawn at the size of the window, in the places of the games' own letters.
#pragma once
#include "draw.h"
#include <map>
struct stbtt_fontinfo;
struct TypeFace {
    struct Letter {
        ImagePtr body, shade; // shapes; the shade leaves out what the letter itself covers
        int x = 0, y = 0;     // from the corner of the letter's place, in points of the image
    };
    enum { OPEN = 0x101 }; // the quotation mark at the start of a quotation; the games have one for both ends
    static bool opens(int before) {
        return !before || before == ' ' || before == 0x8140 || before == '(' || before == '-';
    }
    bool load(const std::string &path) { return main.load(path); }
    bool ok() const { return main.ok(); }
    bool has(int code) { return main.has(code); }
    float narrow = .8f; // width of the natural letters; lines should get no longer than with the game's own
    // Western letters with their natural widths, from a second font; the first one has them all equally wide
    bool loadLatin(const std::string &path) { return latin.load(path); }
    bool natural(int code) { return latin.ok() && (code < 128 || code == OPEN) && latin.has(code); }
    enum Style { JAPANESE, NATURAL, PLAIN }; // PLAIN: a western letter or number with the fixed width
    static bool japanese(const std::string &s);
    static bool western(const std::string &s); // has letters, but no Japanese
    // Of a natural letter, for a height of 16. zoom: points of the screen for one of the game's. The letters are fitted
    // to the points of the screen, so their widths are whole points there.
    float advance(int code, int next, float zoom);
    // A letter of the game's text (Shift JIS). size is the height of its place on the screen, X and Y the corner of the
    // place there; x and y receive the whole point where the image goes.
    const Letter *letter(int code, Style style, bool bold, float size, float X, float Y, float &x, float &y);

  private:
    struct File {
        Bytes data;
        stbtt_fontinfo *info;
        std::map<int, int> known;
        bool ready = false;
        File();
        ~File();
        bool load(const std::string &path);
        bool ok() const { return ready; }
        int glyph(int code);
        bool has(int code) { return glyph(code) != 0; }
    };
    File main, latin;
    struct Fit {              // how a natural letter is brought onto the points of the screen
        float sx = 0, sy = 0; // scale
        int x = 0;            // move, in parts (see parts())
        int advance = 0;      // in points
    };
    std::map<int, Fit> fits; // by code and size
    const Fit &fit(int code, int size);
    void upright(int g, float sx, float sy, int size, int &first, int &last, int &stroke, int &left, int &right);
    std::map<uint64_t, Letter> made;
};
