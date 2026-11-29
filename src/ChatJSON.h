// A small JSON reader for what ChatBridge.h's script hands the app: strings, whole numbers,
// booleans, and skipping whatever else comes.

#pragma once

#include <cstdint>
#include <string>

namespace TwitchTV {

namespace ChatJSON {

inline void skipSpace(const std::string& s, size_t& i)
{
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r'))
        ++i;
}

inline void putUTF8(std::string& out, uint32_t point)
{
    if (point < 0x80)
        out += static_cast<char>(point);
    else if (point < 0x800) {
        out += static_cast<char>(0xc0 | (point >> 6));
        out += static_cast<char>(0x80 | (point & 0x3f));
    } else if (point < 0x10000) {
        out += static_cast<char>(0xe0 | (point >> 12));
        out += static_cast<char>(0x80 | ((point >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (point & 0x3f));
    } else {
        out += static_cast<char>(0xf0 | (point >> 18));
        out += static_cast<char>(0x80 | ((point >> 12) & 0x3f));
        out += static_cast<char>(0x80 | ((point >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (point & 0x3f));
    }
}

inline bool hex4(const std::string& s, size_t i, uint32_t& value)
{
    if (i + 4 > s.size())
        return false;
    value = 0;
    for (size_t k = i; k < i + 4; ++k) {
        char c = s[k];
        int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0)
            return false;
        value = value * 16 + digit;
    }
    return true;
}

// A JSON string at s[i], which is its opening quote, into out. A lone surrogate becomes U+FFFD.
inline bool string(const std::string& s, size_t& i, std::string& out)
{
    if (i >= s.size() || s[i] != '"')
        return false;
    out.clear();
    for (++i; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"') {
            ++i;
            return true;
        }
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i >= s.size())
            return false;
        switch (s[i]) {
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
            uint32_t point = 0;
            if (!hex4(s, i + 1, point))
                return false;
            i += 4;
            uint32_t low = 0;
            if (point >= 0xd800 && point < 0xdc00 && i + 2 < s.size() && s[i + 1] == '\\' && s[i + 2] == 'u' && hex4(s, i + 3, low)
                && low >= 0xdc00 && low < 0xe000) {
                point = 0x10000 + ((point - 0xd800) << 10) + (low - 0xdc00);
                i += 6;
            } else if (point >= 0xd800 && point < 0xe000)
                point = 0xfffd;
            putUTF8(out, point);
            break;
        }
        default: out += s[i]; break;
        }
    }
    return false;
}

// Past the value at s[i], whatever it is, nested no deeper than depth.
inline bool skipValue(const std::string& s, size_t& i, int depth = 8)
{
    skipSpace(s, i);
    if (i >= s.size() || depth <= 0)
        return false;
    char c = s[i];
    if (c == '"') {
        std::string ignored;
        return string(s, i, ignored);
    }
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        ++i;
        while (true) {
            skipSpace(s, i);
            if (i < s.size() && s[i] == close) {
                ++i;
                return true;
            }
            if (c == '{') {
                std::string key;
                if (!string(s, i, key))
                    return false;
                skipSpace(s, i);
                if (i >= s.size() || s[i] != ':')
                    return false;
                ++i;
            }
            if (!skipValue(s, i, depth - 1))
                return false;
            skipSpace(s, i);
            if (i < s.size() && s[i] == ',')
                ++i;
            else if (i >= s.size() || s[i] != close)
                return false;
        }
    }
    size_t start = i;
    while (i < s.size() && (s[i] == '-' || s[i] == '+' || s[i] == '.' || (s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'z') || s[i] == 'E'))
        ++i;
    return i > start;
}

// A whole number at s[i], up to 10^8.
inline bool number(const std::string& s, size_t& i, long& value)
{
    bool negative = i < s.size() && s[i] == '-';
    size_t start = i += negative;
    value = 0;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i)
        value = value < 100000000 ? value * 10 + (s[i] - '0') : value;
    if (i == start)
        return false;
    if (negative)
        value = -value;
    // A fraction or exponent the binding never sends.
    while (i < s.size() && (s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-' || (s[i] >= '0' && s[i] <= '9')))
        ++i;
    return true;
}

// true or false at s[i].
inline bool boolean(const std::string& s, size_t& i, bool& value)
{
    if (!s.compare(i, 4, "true")) {
        value = true;
        i += 4;
        return true;
    }
    if (!s.compare(i, 5, "false")) {
        value = false;
        i += 5;
        return true;
    }
    return false;
}

} // namespace ChatJSON

} // namespace TwitchTV
