// FNV-1a over a string's bytes, 32 bits. The card's picture names come from it, so a change here
// orphans every picture already on a card.

#pragma once

#include <cstdint>
#include <string>

namespace TwitchTV {

inline uint32_t fnv1a(const std::string& text)
{
    uint32_t hash = 2166136261u;
    for (char c : text)
        hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
    return hash;
}

} // namespace TwitchTV
