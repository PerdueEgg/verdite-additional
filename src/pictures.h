// Saves the games' pictures as files, and shows better versions of them from the folder "pictures\custom".
#pragma once
#include "draw.h"
#include <SDL3/SDL.h>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <thread>
struct Pictures {
    ~Pictures();
    // Looks for .png and .jpg files in the folder and all below it. A file belongs to the picture whose 16-digit
    // number stands in its name; the rest of the name does not matter.
    int scan(const std::string &folder);
    int count() const { return (int)files.size(); }
    ImagePtr get(const Image &original); // null = there is no other version
    void ahead(const Image &original);   // it will be needed soon: read it in the background
    static bool save(const Image &m, const std::string &folder, const std::string &name);

  private:
    struct Kept {
        ImagePtr im; // null = the file cannot be read
        long used = 0;
    };
    std::map<uint64_t, std::string> files;
    std::map<uint64_t, Kept> kept;
    std::vector<uint64_t> todo;
    std::set<uint64_t> busy;
    size_t bytes = 0;
    long clock = 0;
    bool stop = false;
    std::mutex lock;
    std::condition_variable wake, ready;
    std::thread worker;
    static ImagePtr read(const std::string &path);
    void keep(uint64_t n, ImagePtr im);
    void work();
    void end();
};
