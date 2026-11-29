// One picture's trip, an emote's or a channel's, on a fetch thread: the SD card's copy when there is one that decodes,
// else Twitch's CDN, whose answer goes on the card once it decodes. Card is anything with
//   bool read(const std::string& id, std::vector<uint8_t>&)
//   bool write(const std::string& id, const std::vector<uint8_t>&)
//   void remove(const std::string& id)
// so the Mac can test it with a card in memory and a Media::Fetcher of its own.

#pragma once

#include "EmoteCache.h"
#include "EmotePng.h"
#include "Fetcher.h"

#include <atomic>
#include <string>
#include <vector>

namespace TwitchTV {

// The static 2.0 picture on the dark theme, 56x56.
inline std::string emoteImageURL(const std::string& id)
{
    return "https://static-cdn.jtvnw.net/emoticons/v2/" + id + "/static/dark/2.0";
}

struct EmoteLoad {
    EmoteFetchQueue::Result result { EmoteFetchQueue::Result::GiveUp };
    EmoteTile tile;
    bool fromCard { false };
    // A new file went on the card.
    bool wrote { false };
    // How many bytes of it, and whether the fetch had to open a connection.
    size_t wroteBytes { 0 };
    // The bytes of a picture that came from the CDN and decoded, on the card or not.
    size_t fetchedBytes { 0 };
    bool newConnection { false };
    int status { 0 };
    std::string why;
};

// The picture under key from url: an emote's or a channel's, PNG or JPEG. onCard false skips the
// card's copy, for a key the card's listing doesn't have, so a new picture costs no failed open.
template<typename Card>
EmoteLoad loadPicture(const std::string& id, const std::string& url, Media::Fetcher& fetcher, Card& card, const std::atomic<bool>& stop, bool onCard = true)
{
    EmoteLoad load;
    std::vector<uint8_t> bytes;
    if (onCard && card.read(id, bytes)) {
        if (decodePicture(bytes.data(), bytes.size(), load.tile, load.why)) {
            load.fromCard = true;
            load.result = EmoteFetchQueue::Result::Done;
            return load;
        }
        // A broken copy goes, and the CDN's comes in its place.
        card.remove(id);
    }
    Media::Response response = fetcher.get(url, stop);
    // A transfer cut short carries its 200 and an error together, and counts as no answer.
    load.status = response.error.empty() ? response.status : 0;
    load.newConnection = response.newConnection;
    bool decoded = load.status == 200 && decodePicture(response.body.data(), response.body.size(), load.tile, load.why);
    if (load.status != 200)
        load.why = response.error.empty() ? "HTTP " + std::to_string(load.status) : response.error;
    load.result = fetchResult(load.status, decoded);
    if (decoded) {
        load.fetchedBytes = response.body.size();
        load.wrote = card.write(id, response.body);
        load.wroteBytes = load.wrote ? response.body.size() : 0;
    }
    return load;
}

template<typename Card>
EmoteLoad loadEmote(const std::string& id, Media::Fetcher& fetcher, Card& card, const std::atomic<bool>& stop, bool onCard = true)
{
    return loadPicture(id, emoteImageURL(id), fetcher, card, stop, onCard);
}

} // namespace TwitchTV
