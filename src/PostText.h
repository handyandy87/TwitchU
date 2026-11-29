// The text of a Miiverse post about a stream, VOD or clip: "I'm watching {channel}'s {kind} on
// Twitch right now." and, with no channel name, "I'm watching a {kind} on Twitch right now." The
// text is at most kPostTextUnits UTF-16 units, the post screen's limit. A long channel name is cut
// and ends in "\xE2\x80\xA6", never inside a surrogate pair. Strings are UTF-8.

#pragma once

#include <cstddef>
#include <string>

namespace TwitchTV {

constexpr size_t kPostTextUnits = 200;

// UTF-16 units of UTF-8 text: two for a four byte sequence, one for any other.
inline size_t utf16Units(const std::string& text)
{
    size_t units = 0;
    for (unsigned char byte : text) {
        if ((byte & 0xC0) == 0x80)
            continue;
        units += byte >= 0xF0 ? 2 : 1;
    }
    return units;
}

// The longest start of text that is at most units UTF-16 units, cut between code points.
inline std::string cutToUnits(const std::string& text, size_t units)
{
    size_t used = 0;
    size_t at = 0;
    while (at < text.size()) {
        auto byte = static_cast<unsigned char>(text[at]);
        size_t length = byte >= 0xF0 ? 4 : byte >= 0xE0 ? 3 : byte >= 0xC0 ? 2 : 1;
        size_t cost = byte >= 0xF0 ? 2 : 1;
        if (used + cost > units)
            break;
        used += cost;
        at += length;
    }
    return text.substr(0, at < text.size() ? at : text.size());
}

// Runs of whitespace as one space, none at either end.
inline std::string oneLine(const std::string& text)
{
    std::string out;
    bool space = false;
    for (char c : text) {
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
            space = !out.empty();
            continue;
        }
        if (space)
            out += ' ';
        space = false;
        out += c;
    }
    return out;
}

// kind is "stream", "VOD" or "clip".
inline std::string postText(const std::string& channel, const std::string& kind)
{
    const std::string tail = " on Twitch right now.";
    std::string name = oneLine(channel);
    if (name.empty())
        return "I'm watching a " + kind + tail;
    size_t room = kPostTextUnits - utf16Units("I'm watching 's " + kind + tail);
    if (utf16Units(name) > room)
        name = cutToUnits(name, room - 1) + "\xE2\x80\xA6";
    return "I'm watching " + name + "'s " + kind + tail;
}

} // namespace TwitchTV
