// What the page's wiiu.chat.messages() hands the app, read into ChatLines and put in the log.
// ChatBridge.h's script has already trimmed every field; this reads it again as if it hadn't.

#pragma once

#include "ChatJSON.h"
#include "ChatLog.h"
#include "ChatText.h"

#include <string>
#include <vector>

namespace TwitchTV {

// The most messages one call takes, past what the binding passes.
constexpr size_t kChatBatchMost = 64;
// Badge pictures kept on a line.
constexpr size_t kChatBadgesMost = 6;

namespace ChatMessagesDetail {

struct RawEmote {
    long start;
    long end;
    std::string id;
};

inline uint8_t badgeBit(const std::string& name)
{
    if (name == "broadcaster")
        return kBadgeBroadcaster;
    if (name == "moderator")
        return kBadgeModerator;
    if (name == "vip")
        return kBadgeVip;
    if (name == "subscriber" || name == "founder")
        return kBadgeSubscriber;
    return 0;
}

// Badge pictures come from Twitch's picture CDN over https and nowhere else.
inline bool badgeUrlOk(const std::string& url)
{
    static const char kPrefix[] = "https://static-cdn.jtvnw.net/";
    return url.size() > sizeof(kPrefix) && url.size() <= 256 && !url.compare(0, sizeof(kPrefix) - 1, kPrefix)
        && url.find_first_of(" \"\\") == std::string::npos;
}

inline bool hexColor(const std::string& text, uint32_t& rgb)
{
    if (text.size() != 7 || text[0] != '#')
        return false;
    rgb = 0;
    for (size_t k = 1; k < 7; ++k) {
        char c = text[k];
        int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0)
            return false;
        rgb = rgb * 16 + digit;
    }
    return true;
}

// Code point ranges, end included, into byte ranges of clean text, end not included. Ones out of
// range, overlapping the one before or with an id that isn't emoteIdOk() are dropped.
inline std::vector<ChatEmote> emoteBytes(const std::string& text, std::vector<RawEmote>& raw)
{
    std::sort(raw.begin(), raw.end(), [](const RawEmote& a, const RawEmote& b) { return a.start < b.start; });
    std::vector<size_t> starts;
    for (size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xc0) != 0x80)
            starts.push_back(i);
    }
    starts.push_back(text.size());
    std::vector<ChatEmote> out;
    long after = -1;
    for (auto& e : raw) {
        if (e.start <= after || e.start < 0 || e.end < e.start || static_cast<size_t>(e.end) + 1 >= starts.size() || !emoteIdOk(e.id))
            continue;
        out.push_back({ static_cast<uint16_t>(starts[e.start]), static_cast<uint16_t>(starts[e.end + 1]), e.id });
        after = e.end;
    }
    return out;
}

// text cut to its first most code points.
inline std::string firstPoints(const std::string& text, size_t most)
{
    size_t count = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xc0) != 0x80 && count++ == most)
            return text.substr(0, i);
    }
    return text;
}

inline bool stringList(const std::string& s, size_t& i, std::vector<std::string>& out)
{
    using namespace ChatJSON;
    if (i >= s.size() || s[i] != '[')
        return skipValue(s, i);
    ++i;
    while (true) {
        skipSpace(s, i);
        if (i < s.size() && s[i] == ']') {
            ++i;
            return true;
        }
        std::string value;
        if (i < s.size() && s[i] == '"') {
            if (!string(s, i, value))
                return false;
            if (out.size() < 8)
                out.push_back(value);
        } else if (!skipValue(s, i))
            return false;
        skipSpace(s, i);
        if (i < s.size() && s[i] == ',')
            ++i;
        else if (i >= s.size() || s[i] != ']')
            return false;
    }
}

// An object of fields at s[i], each handed to field(key, i) with i on its value. field moves i
// past the value or answers false.
template<typename Field>
inline bool object(const std::string& s, size_t& i, Field field)
{
    using namespace ChatJSON;
    skipSpace(s, i);
    if (i >= s.size() || s[i] != '{')
        return false;
    ++i;
    while (true) {
        skipSpace(s, i);
        if (i < s.size() && s[i] == '}') {
            ++i;
            return true;
        }
        std::string key;
        if (!string(s, i, key))
            return false;
        skipSpace(s, i);
        if (i >= s.size() || s[i] != ':')
            return false;
        ++i;
        skipSpace(s, i);
        if (!field(key, i))
            return false;
        skipSpace(s, i);
        if (i < s.size() && s[i] == ',')
            ++i;
        else if (i >= s.size() || s[i] != '}')
            return false;
    }
}

inline bool emoteList(const std::string& s, size_t& i, std::vector<RawEmote>& out)
{
    using namespace ChatJSON;
    if (i >= s.size() || s[i] != '[')
        return skipValue(s, i);
    ++i;
    while (true) {
        skipSpace(s, i);
        if (i < s.size() && s[i] == ']') {
            ++i;
            return true;
        }
        RawEmote e { -1, -1, { } };
        bool read = object(s, i, [&](const std::string& key, size_t& at) {
            if (key == "start" || key == "end")
                return number(s, at, key == "start" ? e.start : e.end);
            if (key == "id" && at < s.size() && s[at] == '"')
                return string(s, at, e.id);
            return skipValue(s, at);
        });
        if (!read)
            return false;
        if (out.size() < 64)
            out.push_back(std::move(e));
        skipSpace(s, i);
        if (i < s.size() && s[i] == ',')
            ++i;
        else if (i >= s.size() || s[i] != ']')
            return false;
    }
}

} // namespace ChatMessagesDetail

// The JSON array into lines, at most kChatBatchMost, with clean text, a readable name color and
// emotes as byte ranges. A deletion comes back as a line with deleted set. False when the JSON
// can't be read; out then holds the messages before the bad part.
inline bool parseChatMessages(const std::string& s, std::vector<ChatLine>& out)
{
    using namespace ChatJSON;
    using namespace ChatMessagesDetail;
    size_t i = 0;
    skipSpace(s, i);
    if (i >= s.size() || s[i] != '[')
        return false;
    ++i;
    while (true) {
        skipSpace(s, i);
        if (i < s.size() && s[i] == ']')
            return true;
        ChatLine line;
        std::string display, color;
        std::vector<std::string> badges;
        std::vector<RawEmote> emotes;
        bool read = object(s, i, [&](const std::string& key, size_t& at) {
            bool isString = at < s.size() && s[at] == '"';
            if (isString && key == "id")
                return string(s, at, line.id);
            if (isString && key == "login")
                return string(s, at, line.login);
            if (isString && key == "display")
                return string(s, at, display);
            if (isString && key == "color")
                return string(s, at, color);
            if (isString && key == "text")
                return string(s, at, line.text);
            if (key == "badges")
                return stringList(s, at, badges);
            if (key == "badgeUrls")
                return stringList(s, at, line.badgeUrls);
            if (key == "emotes")
                return emoteList(s, at, emotes);
            if (key == "first")
                return boolean(s, at, line.first) || skipValue(s, at);
            if (key == "deleted")
                return boolean(s, at, line.deleted) || skipValue(s, at);
            if (key == "action")
                return boolean(s, at, line.action) || skipValue(s, at);
            if (key == "reply" && at < s.size() && s[at] == '{') {
                line.reply = true;
                return object(s, at, [&](const std::string& field, size_t& k) {
                    if (field == "display" && k < s.size() && s[k] == '"')
                        return string(s, k, line.replyName);
                    if (field == "text" && k < s.size() && s[k] == '"')
                        return string(s, k, line.replyText);
                    return skipValue(s, k);
                });
            }
            return skipValue(s, at);
        });
        if (!read)
            return false;
        line.login = firstPoints(cleanChatText(line.login), 25);
        line.name = firstPoints(cleanChatText(display.empty() ? line.login : display), 64);
        line.text = firstPoints(cleanChatText(line.text), 500);
        line.replyName = firstPoints(cleanChatText(line.replyName), 64);
        line.replyText = firstPoints(cleanChatText(line.replyText), 120);
        uint32_t rgb = 0;
        line.color = readableNameColor(hexColor(color, rgb) ? rgb : fallbackNameColor(line.login));
        for (auto& badge : badges)
            line.badges |= badgeBit(badge);
        line.emotes = emoteBytes(line.text, emotes);
        std::vector<std::string> urls;
        for (auto& url : line.badgeUrls) {
            if (urls.size() < kChatBadgesMost && badgeUrlOk(url))
                urls.push_back(std::move(url));
        }
        line.badgeUrls = std::move(urls);
        if (out.size() < kChatBatchMost)
            out.push_back(std::move(line));
        skipSpace(s, i);
        if (i < s.size() && s[i] == ',')
            ++i;
        else if (i >= s.size() || s[i] != ']')
            return false;
    }
}

// What putting a batch in the log did.
struct ChatAdded {
    size_t lines { 0 };
    long height { 0 };
    bool cleared { false };
};

// A deletion's line, laid out again with its message gone.
inline void deleteChatLine(ChatLog& log, size_t index, double width, const ChatMeasure& measure)
{
    ChatLine& line = log.at(index);
    if (line.deleted)
        return;
    uint16_t before = line.height;
    line.deleted = true;
    std::string().swap(line.text);
    std::vector<ChatEmote>().swap(line.emotes);
    layoutChatLine(line, width, measure);
    log.changed(index, before);
}

// Lays out again every line whose rows were made for another width or other emote pictures than it
// has now, and returns how many that was. Their heights follow into the log's total.
inline size_t relayoutChatLog(ChatLog& log, double width, const ChatMeasure& measure)
{
    size_t redone = 0;
    for (size_t i = 0; i < log.size(); ++i) {
        ChatLine& line = log.at(i);
        if (line.emotes.empty() || !chatLineStale(line, width))
            continue;
        uint16_t before = line.height;
        layoutChatLine(line, width, measure);
        log.changed(i, before);
        ++redone;
    }
    return redone;
}

// lines from parseChatMessages into log, each laid out for width. A deletion with an id takes that
// message away, one with a login all of that user's, one with neither clears the log.
inline ChatAdded addChatMessages(ChatLog& log, std::vector<ChatLine>& lines, double width, const ChatMeasure& measure)
{
    ChatAdded added;
    for (auto& line : lines) {
        if (line.deleted) {
            if (line.id.empty() && line.login.empty()) {
                log.clear();
                added = { };
                added.cleared = true;
                continue;
            }
            for (size_t k = 0; k < log.size(); ++k) {
                const ChatLine& kept = log.at(k);
                if (line.id.empty() ? kept.login == line.login : kept.id == line.id)
                    deleteChatLine(log, k, width, measure);
            }
            continue;
        }
        layoutChatLine(line, width, measure);
        added.height += line.height;
        ++added.lines;
        log.add(std::move(line));
    }
    return added;
}

} // namespace TwitchTV
