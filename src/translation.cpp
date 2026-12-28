#include "translation.h"
#include "data.h"
#include <vector>
#include <cstring>
// ---------------------------------------------------------------- the .ods file: a zip with content.xml in it
static bool unzip(const Bytes &z, const char *name, std::string &out) {
    if (z.size() < 22)
        return false;
    size_t e = z.size() - 22;
    while (e > 0 && rd32(&z[e]) != 0x06054b50)
        e--;
    if (rd32(&z[e]) != 0x06054b50)
        return false;
    size_t p = rd32(&z[e + 16]);
    for (int i = 0, n = rd16(&z[e + 10]); i < n; i++) {
        if (p + 46 > z.size() || rd32(&z[p]) != 0x02014b50)
            return false;
        size_t packed = rd32(&z[p + 20]), full = rd32(&z[p + 24]), nl = rd16(&z[p + 28]), at = rd32(&z[p + 42]);
        int how = rd16(&z[p + 10]);
        if (p + 46 + nl > z.size())
            return false;
        if (nl == strlen(name) && !memcmp(&z[p + 46], name, nl)) {
            if (at + 30 > z.size())
                return false;
            at += 30 + rd16(&z[at + 26]) + rd16(&z[at + 28]);
            if (at > z.size() || packed > z.size() - at || full > 200u << 20)
                return false;
            if (how == 0) {
                out.assign((const char *)&z[at], packed);
                return true;
            }
            return how == 8 && inflate_raw(&z[at], packed, full, out);
        }
        p += 46 + nl + rd16(&z[p + 30]) + rd16(&z[p + 32]);
    }
    return false;
}
static void utf8(std::string &o, uint32_t c) {
    if (c < 0x80)
        o += (char)c;
    else if (c < 0x800) {
        o += (char)(0xc0 | c >> 6);
        o += (char)(0x80 | (c & 63));
    } else if (c < 0x10000) {
        o += (char)(0xe0 | c >> 12);
        o += (char)(0x80 | (c >> 6 & 63));
        o += (char)(0x80 | (c & 63));
    } else {
        o += (char)(0xf0 | c >> 18);
        o += (char)(0x80 | (c >> 12 & 63));
        o += (char)(0x80 | (c >> 6 & 63));
        o += (char)(0x80 | (c & 63));
    }
}
static std::string unescape(const std::string &s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        size_t e;
        if (s[i] != '&' || (e = s.find(';', i)) == std::string::npos) {
            o += s[i];
            continue;
        }
        std::string n = s.substr(i + 1, e - i - 1);
        if (n == "amp")
            o += '&';
        else if (n == "lt")
            o += '<';
        else if (n == "gt")
            o += '>';
        else if (n == "quot")
            o += '"';
        else if (n == "apos")
            o += '\'';
        else if (n.size() > 1 && n[0] == '#')
            utf8(o, n[1] == 'x' ? (uint32_t)strtoul(n.c_str() + 2, nullptr, 16) : (uint32_t)atoi(n.c_str() + 1));
        i = e;
    }
    return o;
}
static std::string attribute(const std::string &tag, const char *name) {
    std::string k = std::string(" ") + name + "=\"";
    size_t a = tag.find(k);
    if (a == std::string::npos)
        return "";
    a += k.size();
    size_t b = tag.find('"', a);
    return b == std::string::npos ? "" : unescape(tag.substr(a, b - a));
}
typedef std::vector<std::vector<std::string>> Table;
static void tables(const std::string &x, std::map<std::string, Table> &out) {
    Table *t = nullptr;
    std::vector<std::string> row;
    std::string cell;
    bool in = false, text = false;
    int again = 1, skip = 0, paragraphs = 0;
    auto endCell = [&] {
        if (!cell.empty() || again < 64)
            for (int i = 0; i < again && row.size() < 64; i++)
                row.push_back(cell);
        in = false;
    };
    for (size_t i = 0; i < x.size();) {
        if (x[i] != '<') {
            size_t e = x.find('<', i);
            if (e == std::string::npos)
                e = x.size();
            if (in && text && !skip)
                cell += unescape(x.substr(i, e - i));
            i = e;
            continue;
        }
        size_t e = x.find('>', i);
        if (e == std::string::npos)
            break;
        std::string tag = x.substr(i + 1, e - i - 1);
        i = e + 1;
        bool close = tag[0] == '/', single = tag.size() && tag.back() == '/';
        std::string n = tag.substr(close, tag.find_first_of(" /", close) - close);
        if (n == "office:annotation" || n == "draw:frame") { // comments and pictures
            if (close)
                skip--;
            else if (!single)
                skip++;
        } else if (skip)
            continue;
        else if (n == "table:table")
            t = close ? nullptr : &out[attribute(tag, "table:name")];
        else if (n == "table:table-row") {
            if (close || single) {
                if (t)
                    t->push_back(row);
                row.clear();
            } else
                row.clear();
        } else if (n == "table:table-cell" || n == "table:covered-table-cell") {
            if (close)
                endCell();
            else {
                std::string r = attribute(tag, "table:number-columns-repeated");
                again = r.empty() ? 1 : atoi(r.c_str());
                cell.clear();
                paragraphs = 0;
                in = true;
                if (single)
                    endCell();
            }
        } else if (n == "text:p" && in) {
            text = !close && !single;
            if (!close && paragraphs++)
                cell += '\n';
        } else if (n == "text:s" && in) {
            std::string c = attribute(tag, "text:c");
            cell.append(c.empty() ? 1 : std::min(200, atoi(c.c_str())), ' ');
        } else if (n == "text:tab" && in)
            cell += ' ';
        else if (n == "text:line-break" && in)
            cell += '\n';
    }
}
// ---------------------------------------------------------------- letters
std::string to_game(const std::string &s) {
    static const struct {
        const char *from, *to;
    } T[] = {{"\u2018", "'"},        {"\u2019", "'"},        {"\u201c", "\""},       {"\u201d", "\""},
             {"\u2026", "..."},      {"\u2013", "-"},        {"\u2014", "--"},       {"\u2015", "--"},
             {"\u00a0", " "},        {"\u3000", " "},        {"\u226a", "\x81\xe1"}, {"\u226b", "\x81\xe2"},
             {"\u2190", "\x81\xa9"}, {"\u2192", "\x81\xa8"}, {"\u30fb", "\x81\x45"}, {"\u00e9", "e"},
             {"\u00e8", "e"},        {"\u00ea", "e"},        {"\u00e1", "a"},        {"\u00e0", "a"},
             {"\u00e2", "a"},        {"\u00e7", "c"},        {"\u00ef", "i"},        {"\u00f1", "n"},
             {"\u00f3", "o"},        {"\u00f6", "o"},        {"\u00fc", "u"},        {"\uff08", "("},
             {"\uff09", ")"}};
    std::string o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        if (c < 0x80) {
            if (c == '#')
                o += '#'; // the game writes this sign twice
            if (c != '\r')
                o += (char)c;
            i++;
            continue;
        }
        bool found = false;
        for (auto &t : T)
            if (!s.compare(i, strlen(t.from), t.from)) {
                o += t.to;
                i += strlen(t.from);
                found = true;
                break;
            }
        if (found)
            continue;
        o += '?';
        for (i++; i < s.size() && (s[i] & 0xc0) == 0x80; i++)
            ;
    }
    return o;
}
// ---------------------------------------------------------------- the sheets
bool Translation::load(const std::string &path, std::string &err) {
    text.clear();
    Bytes z;
    if (FILE *f = open_utf8(path)) {
        uint8_t b[65536];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)))
            z.insert(z.end(), b, b + n);
        fclose(f);
    } else {
        err = "The workbook could not be opened.";
        return false;
    }
    std::string x;
    if (!unzip(z, "content.xml", x)) {
        err = "This file is not an .ods workbook.";
        return false;
    }
    std::map<std::string, Table> T;
    tables(x, T);
    for (auto &q : T) {
        const Table &t = q.second;
        if (t.empty())
            continue;
        std::map<std::string, size_t> C;
        for (size_t i = 0; i < t[0].size(); i++)
            C.insert({t[0][i], i});
        auto get = [&](const std::vector<std::string> &r, const char *c) {
            auto i = C.find(c);
            return i == C.end() || i->second >= r.size() ? std::string() : r[i->second];
        };
        bool named = C.count("Message key") > 0;
        if (!named && (!C.count("Key") || !C.count("Mod EN")))
            continue;
        for (size_t i = 1; i < t.size(); i++) {
            const auto &r = t[i];
            std::string m = get(r, named ? "Mod EN message" : "Mod EN"), who = get(r, "Speaker EN");
            if (named && !get(r, "Name key").empty() && !get(r, "Mod EN name").empty())
                text[get(r, "Name key")] = to_game(get(r, "Mod EN name"));
            if (m.empty())
                continue;
            if (!who.empty())
                m = who + ": \"" + m + "\"";
            m = to_game(m);
            std::string keys = get(r, named ? "Message key" : "Key") + "," + get(r, "Also used at");
            for (size_t a = 0; a < keys.size();) {
                size_t b = keys.find(',', a);
                if (b == std::string::npos)
                    b = keys.size();
                std::string k = keys.substr(a, b - a);
                while (!k.empty() && k[0] == ' ')
                    k.erase(0, 1);
                while (!k.empty() && k.back() == ' ')
                    k.pop_back();
                if (!k.empty())
                    text[k] = m;
                a = b + 1;
            }
        }
    }
    if (text.empty()) {
        err = "No translated text was found in the workbook.";
        return false;
    }
    return true;
}
