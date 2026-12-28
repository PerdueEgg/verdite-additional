// Draws a picture on the graphics card, at any size.
#pragma once
#include "draw.h"
#include "pictures.h"
#include <SDL3/SDL.h>
#include <map>
struct Gpu {
    SDL_Renderer *r = nullptr;
    bool smooth = true;
    Pictures *custom = nullptr;
    void draw(const Shot &s, const SDL_FRect &to); // into this part of the window
    void forget();                                 // the textures are gone

  private:
    struct Key {
        uint64_t id;
        int u, v, w, h;
        bool operator<(const Key &o) const {
            return id != o.id ? id < o.id : u != o.u ? u < o.u : v != o.v ? v < o.v : w != o.w ? w < o.w : h < o.h;
        }
    };
    struct Kept {
        SDL_Texture *t = nullptr;
        long used = 0;
        bool smooth = true, custom = false;
    };
    std::map<Key, Kept> kept;
    std::vector<SDL_Texture *> layers; // for pictures that shine through
    int lw = 0, lh = 0;
    long frame = 0;
    uint64_t ids = 0;
    float k = 1;
    SDL_Texture *texture(const Image &m, int u, int v, int w, int h, bool letters);
    void list(const Shot &s, float x, float y, float l, float t, float rr, float b, int deep);
};
