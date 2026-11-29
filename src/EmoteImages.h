// Emote pictures for the chat screen and the emote grid, by Twitch emote id. get() never waits: an
// emote it hasn't got yet is asked for and draws as its name until take() brings it in. The
// pictures come from the SD card's copies or from Twitch's CDN on six fetch threads that share
// their connections, which decode them too. Pictures in chat messages go first, then the picker's
// tiles in the order they were drawn, and a tile the picker stops drawing leaves the queue before
// it starts. A channel's emotes are fetched to the card ahead of time on two of the six, so the
// picker mostly finds them there. New files reach the card through the SD writer. Decoded tiles stay
// in memory up to 4 MB, least recently drawn going first; the card keeps up to 500 PNG files, least
// recently used going first. A channel's picture takes the same path under its own key, PNG or JPEG.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

typedef struct _cairo_surface cairo_surface_t;

namespace TwitchTV {

// The cache key for a channel's picture: the login's letters, digits and underscores, then the
// URL's FNV-1a hash, so a new picture gets a new key and file. Never an emote id, which is a
// number or starts with "emotesv2_".
inline std::string avatarKey(const std::string& login, const std::string& url)
{
    std::string key = "avatar_";
    for (char c : login) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')
            key += c;
    }
    uint32_t hash = 2166136261u;
    for (char c : url)
        hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
    char hex[10];
    snprintf(hex, sizeof(hex), "_%08x", hash);
    return key.substr(0, 40) + hex;
}

// An emote id: 1 to 64 letters, digits and underscores, so it can name a file on the card and sit
// in the CDN's URL without changing either.
inline bool emoteIdOk(const std::string& id)
{
    if (id.empty() || id.size() > 64)
        return false;
    for (char c : id) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'))
            return false;
    }
    return true;
}

// Only Twitch's picture CDN, over https, is fetched for a channel picture.
inline bool avatarURLOk(const std::string& url)
{
    static const char kPrefix[] = "https://static-cdn.jtvnw.net/";
    return url.size() > sizeof(kPrefix) && url.size() <= 256 && !url.compare(0, sizeof(kPrefix) - 1, kPrefix)
        && url.find_first_of(" \"\\") == std::string::npos;
}

struct EmoteImages {
    struct Options {
        // PEM roots and the agent, as the page's own requests use.
        std::string caFile;
        std::string userAgent;
        // The folder on the SD card for the picture files, made when it isn't there.
        std::string folder;
        // A folder of the older layout's files, taken off the card in turns on the SD writer. Empty
        // for none.
        std::string oldFolder;
        std::function<void(const std::string&)> log;
        // Fetches in flight at most, 1 to 8.
        size_t fetches { 6 };
        // Whether warm() fetches anything.
        bool warm { true };
    };
    static constexpr size_t kMemoryBytes = 4 * 1024 * 1024;
    static constexpr size_t kCardFiles = 500;

    // Starts the fetch threads. False when they couldn't start, and then get() stays empty. Engine
    // thread, like everything here.
    static bool start(Options);
    // Stops and joins the fetch threads and lets go of every picture.
    static void stop();
    // The pictures that came in since the last call, into the cache. True when any did, so the
    // screen draws again.
    static bool take();
    // The emote's picture, owned by the cache and good until the next take(), or null when there's
    // none yet.
    static cairo_surface_t* get(const std::string& id);
    // A picker tile's picture, the same way. Draw the tiles between beginPicker() and endPicker(),
    // top left first: the ones this pass didn't ask for that are still waiting are dropped, and
    // endPicker() with nothing asked drops the lot.
    static cairo_surface_t* tile(const std::string& id);
    static void beginPicker();
    static void endPicker();
    // Fetches ids to the card behind everything else, up to 160 pictures and 1 MiB of files, and
    // skips the ones the card has. replace drops the ones from before that haven't started, for another
    // channel's set.
    static void warm(const std::vector<std::string>& ids, bool replace);
    // The same for a channel's picture: key from avatarKey(), url from the page.
    static cairo_surface_t* picture(const std::string& key, const std::string& url);

    // Pictures asked for, brought in and given up on since start(), emotes, channel pictures and
    // badges together.
    struct Counts {
        unsigned asked { 0 };
        unsigned loaded { 0 };
        unsigned failed { 0 };
        bool operator!=(const Counts& o) const { return asked != o.asked || loaded != o.loaded || failed != o.failed; }
    };
    static Counts counts();
};

} // namespace TwitchTV
