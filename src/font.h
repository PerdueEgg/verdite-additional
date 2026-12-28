// The sharp lettering: a TrueType font drawn at the size of the window, in the places of the games' own letters.
#pragma once
#include "draw.h"
#include <map>
struct stbtt_fontinfo;
struct TypeFace {
    struct Letter {
        ImagePtr body, shade; // shapes; the shade leaves out what the letter itself covers
        float x = 0, y = 0;   // from the corner of the letter's place, in points of the image
        int size = 16;        // points of the image for the 16 of the game's letters
    };
    enum { OPEN = 0x101 }; // the quotation mark at the start of a quotation; the games have one for both ends
    static bool opens(int before) {
        return !before || before == ' ' || before == 0x8140 || before == '(' || before == '-';
    }
    TypeFace();
    ~TypeFace();
    bool load(const std::string &path);
    bool ok() const { return ready; }
    bool has(int code);
    // a letter of the game's text (Shift JIS); size is the height of its place on the screen
    const Letter *letter(int code, float size, bool bold);
    void ink(int code, float &left, float &right); // where the letter really is, for a place 16 high

  private:
    Bytes file;
    stbtt_fontinfo *info;
    bool ready = false;
    std::map<uint64_t, Letter> made;
    std::map<int, std::pair<float, float>> inks;
    std::map<int, int> known;
    int glyph(int code);
    float start(int code); // of the letter's own box in its place, for a height of 1
};
