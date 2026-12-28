// What a picture is made of. The games only list the parts; soft() puts them together at the PSP's 480 x 272 points and
// gpu.cpp does it on the graphics card in any size.
#pragma once
#include "data.h"
#include <memory>
struct Shot;
typedef std::shared_ptr<const Shot> ShotPtr;
typedef std::shared_ptr<const Image> ImagePtr;
struct Mat {
    float a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;
};
struct Op {
    enum Kind { TILE, QUAD, SHOT } kind = TILE;
    ImagePtr im;                          // null = one color
    int u = 0, v = 0, w = 0, h = 0;       // part of the image
    Mat m;                                // QUAD
    float x = 0, y = 0, dw = 0, dh = 0;   // place, before the matrix
    uint32_t col = 0xffffffff;            // TILE: only the lower 24 bits
    float a = 1;                          // TILE and SHOT
    bool mono = false;                    // TILE: the image gives only the shape
    bool add = false;                     // light is added
    bool text = false;                    // a letter made for this size: goes on whole points of the screen
    float l = 0, t = 0, r = 480, b = 272; // nothing is drawn outside
    ShotPtr shot;                         // SHOT: another picture as a part of this one
};
struct Shot {
    std::vector<Op> ops;
    int deep = 0; // pictures inside pictures
    mutable std::vector<uint32_t> done;
    const std::vector<uint32_t> &pixels() const;
    void add(const Op &o) {
        done.clear();
        ops.push_back(o);
        if (o.shot)
            deep = std::max(deep, o.shot->deep + 1);
    }
};
// an image that lives as long as the game does
inline ImagePtr borrowed(const Image &i) {
    return ImagePtr(std::shared_ptr<void>(), &i);
}
