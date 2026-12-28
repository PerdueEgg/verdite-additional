// Plays the PSP's film files (.pmf): H.264 pictures and ATRAC3+ sound.
#pragma once
#include "data.h"
#include "sound.h"
class ISVCDecoder;
struct ATRAC3PContext;
struct Movie {
    bool open(Disc &d, const std::string &name, Sound &s);
    bool step(double seconds);
    void close();
    bool playing() const { return dec != nullptr; }
    std::vector<uint32_t> px;
    ~Movie() { close(); }

  private:
    Disc *disc = nullptr;
    Sound *snd = nullptr;
    std::string file;
    uint64_t at = 0, size = 0;
    Bytes buf;
    size_t pos = 0;
    Bytes video, audio;
    size_t vpos = 0, apos = 0;
    ISVCDecoder *dec = nullptr;
    ATRAC3PContext *a3 = nullptr;
    int align = 0, skip = 0;
    long shown = 0, got = 0;
    double t = 0;
    bool over = false;
    std::vector<std::vector<uint32_t>> ready;
    std::vector<float> bl, br;
    bool demux();
    bool picture();
    void sound();
    void keep(unsigned char **p, int w, int h, int sy, int sc);
};
