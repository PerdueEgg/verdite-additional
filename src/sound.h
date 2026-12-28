#pragma once
#include "data.h"
#include <mutex>
struct Sound {
    struct Wave {
        std::vector<int16_t> s;
        int rate = 22050, loop = -1;
    };
    struct Voice {
        int id = -1;
        const Wave *w = nullptr;
        double pos = 0, rate = 1;
        float vol = 0;
        int wait = 0, again = 0, gap = 0;
    };
    std::mutex lock;
    std::map<int, Wave> waves;
    Voice voice[24];
    float master = 1, music = 1, effects = 1;
    void add(int id, const Bytes &hvg);
    void play(int id, int vol, int tone = 0, int times = 1, int gapMs = 0);
    void stop(int id);
    void volume(int id, int vol);
    void stopAll();
    std::vector<std::pair<int, int>> loops();
    void bgm(const Bytes &at3, int id, int vol, int outMs, int inMs);
    void bgmStop(int ms);
    void bgmVolume(int v);
    void filmStart(), filmStop();
    void film(const float *l, const float *r, int n);
    double filmTime();
    int filmLeft(); // sound of a film
    std::vector<float> filmL, filmR;
    size_t filmAt = 0;
    long long filmDone = 0;
    bool filmOn = false;
    void mix(float *out, int frames); // 44100 Hz, stereo
    int bgmId = -1, bgmVol = 127;
    struct Music;
    Music *cur = nullptr, *old = nullptr;
    float curGain = 0, curStep = 0, oldGain = 0, oldStep = 0, volNow = 1;
    ~Sound();
};
