// An emote's PNG or a channel's picture decoded into cairo's ARGB32: premultiplied, a uint32_t a
// pixel in the CPU's byte order. Callable from any thread.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace TwitchTV {

struct EmoteTile {
    int width { 0 };
    int height { 0 };
    std::vector<uint32_t> pixels;

    size_t bytes() const { return pixels.size() * sizeof(uint32_t); }
};

// Twitch's 2.0 pictures are 56x56 and about 1.6 KB; anything past these is refused.
constexpr size_t kEmotePngMostBytes = 64 * 1024;
constexpr int kEmotePngMostSide = 128;

// False, with why, for bytes that aren't a PNG, are too big in bytes or sides, or don't decode.
bool decodeEmotePng(const uint8_t* bytes, size_t size, EmoteTile& tile, std::string& why);

// The same for a JPEG, with libjpeg (EmoteJpeg.cpp), opaque. CMYK ones are refused.
bool decodeEmoteJpeg(const uint8_t* bytes, size_t size, EmoteTile& tile, std::string& why);

// A PNG or a JPEG, by its first bytes. Channel pictures come as either.
inline bool decodePicture(const uint8_t* bytes, size_t size, EmoteTile& tile, std::string& why)
{
    if (bytes && size >= 3 && bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff)
        return decodeEmoteJpeg(bytes, size, tile, why);
    return decodeEmotePng(bytes, size, tile, why);
}

} // namespace TwitchTV
