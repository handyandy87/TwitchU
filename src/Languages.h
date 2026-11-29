// The languages every request asks for in Accept-Language, and the page's navigator.language: the
// console's language and region looked up in a fixed table of tags Twitch knows. Twitch's GraphQL
// gives Home's shelves empty titles when Accept-Language is missing or empty, or when any tag in it
// is one Twitch doesn't know, so only the table's tags ever go out. The engine left alone maps
// newlib's "C.UTF-8" to en-US, so the app sets its own list to follow the console's language.

#pragma once

#include <string>
#include <vector>

namespace TwitchTV {

// US English, then English: what an unknown, unread or empty language or region gets.
inline std::vector<std::string> twitchLanguages()
{
    return { "en-US", "en" };
}

struct LanguageTags {
    const char* region;
    const char* language;
    const char* tags[2];
};

// Region (US, EU or JP) and language (the console's two lowercase letters) to the tags sent, every
// tag one Twitch answered with localized shelf titles. US gets the Americas' regional tags, EU the
// plain languages, JP Japanese only, since that's the one language a Japanese console has.
inline const std::vector<LanguageTags>& languageTable()
{
    static const std::vector<LanguageTags> table = {
        { "US", "en", { "en-US", "en" } },
        { "US", "es", { "es-MX", "es" } },
        { "US", "pt", { "pt-BR", "pt" } },
        { "US", "fr", { "fr-CA", "fr" } },
        { "JP", "ja", { "ja-JP", "ja" } },
        { "EU", "en", { "en-GB", "en" } },
        { "EU", "fr", { "fr", nullptr } },
        { "EU", "de", { "de", nullptr } },
        { "EU", "es", { "es", nullptr } },
        { "EU", "it", { "it", nullptr } },
        { "EU", "nl", { "nl", nullptr } },
        { "EU", "pt", { "pt", nullptr } },
        { "EU", "ru", { "ru", nullptr } },
        { "EU", "zh", { "zh", nullptr } },
        { "EU", "ko", { "ko", nullptr } },
    };
    return table;
}

// The table's tags for this language and region, or twitchLanguages() when the pair isn't in it.
// Matches exactly, so nothing computed from the inputs ever gets through.
inline std::vector<std::string> twitchLanguages(const std::string& language, const std::string& region)
{
    for (auto& entry : languageTable()) {
        if (region != entry.region || language != entry.language)
            continue;
        std::vector<std::string> tags;
        for (const char* tag : entry.tags) {
            if (tag)
                tags.push_back(tag);
        }
        return tags;
    }
    return twitchLanguages();
}

// The tags joined the way the engine's request headers join them into one Accept-Language line,
// for the log.
inline std::string languagesLine(const std::vector<std::string>& tags)
{
    std::string line;
    for (auto& tag : tags)
        line += (line.empty() ? "" : ", ") + tag;
    return line;
}

} // namespace TwitchTV
