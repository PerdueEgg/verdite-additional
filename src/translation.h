// Text from a translation workbook (.ods), as key -> text in the game's own encoding.
#pragma once
#include <map>
#include <string>
struct Translation {
    std::map<std::string, std::string> text; // common#012, scene/027#003, command#01, tab#1, item#070 ...
    bool load(const std::string &path, std::string &err);
};
std::string to_game(const std::string &utf8); // plain letters; typographic quotes, dashes and accents are replaced
