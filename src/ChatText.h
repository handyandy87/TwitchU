// Chat text for the GamePad's chat screen with no drawing, so the Mac can test it: cleaning UTF-8,
// splitting it into what can't be broken apart, name colors, and laying a line out into rows of
// pieces. Widths come from a ChatMeasure, which is cairo's on the console and a made-up one in tests.
//
// A line keeps the rows it was laid out into with the width and the emote pictures they were made
// for. layoutChatLine redoes them from nothing; chatLineStale says whether that is due.
//
// A line lays out as: the "First chat" tag, badges, the name, a colon, then the message, wrapped at
// spaces with continuation rows indented. A word wider than a row breaks between clusters. Work is
// one measure per word, emote and cluster, so a 500 character message costs at most about 500.

#pragma once

#include "ChatLog.h"
#include "EmoteImages.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace TwitchTV {

namespace ChatText {
// Sizes at 854x480: Starshot's chat at 15 px text on 21 px rows.
constexpr int kText = 15;
constexpr int kPitch = 21;
constexpr int kReplyHeight = 16;
constexpr float kBadge = 14;
constexpr float kBadgeGap = 4;
constexpr float kChipPad = 5;
constexpr float kEmoteImage = 20;
constexpr float kIndent = 12;
constexpr float kFirstTagPad = 6;
constexpr int kClusterMost = 32;
constexpr const char* kFirstTag = "First chat";
constexpr const char* kDeleted = "<message deleted>";
constexpr const char* kColon = ": ";
constexpr uint32_t kBackground = 0x18181b;
} // namespace ChatText

enum class ChatFont : uint8_t { Regular, Bold, Chip, Small };

// The width text[0, length) takes in font.
using ChatMeasure = std::function<double(const char* text, size_t length, ChatFont font)>;

// text with every byte that doesn't start or finish a well-formed UTF-8 sequence as U+FFFD and
// control characters as spaces, so cairo never sees what puts it in an error state.
inline std::string cleanChatText(const std::string& text)
{
    static const char kReplacement[] = "\xef\xbf\xbd";
    std::string out;
    out.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        unsigned char lead = static_cast<unsigned char>(text[i]);
        size_t length = lead < 0x80 ? 1 : (lead >= 0xc2 && lead < 0xe0) ? 2 : (lead >= 0xe0 && lead < 0xf0) ? 3 : (lead >= 0xf0 && lead < 0xf5) ? 4 : 0;
        bool good = length && i + length <= text.size();
        for (size_t k = 1; good && k < length; ++k)
            good = (static_cast<unsigned char>(text[i + k]) & 0xc0) == 0x80;
        // Overlong three and four byte forms, surrogates and past U+10FFFF.
        if (good && length == 3) {
            unsigned char second = static_cast<unsigned char>(text[i + 1]);
            good = !(lead == 0xe0 && second < 0xa0) && !(lead == 0xed && second >= 0xa0);
        } else if (good && length == 4) {
            unsigned char second = static_cast<unsigned char>(text[i + 1]);
            good = !(lead == 0xf0 && second < 0x90) && !(lead == 0xf4 && second >= 0x90);
        }
        if (!good) {
            out += kReplacement;
            ++i;
        } else if (length == 1 && (lead < 0x20 || lead == 0x7f)) {
            out += ' ';
            ++i;
        } else {
            out.append(text, i, length);
            i += length;
        }
    }
    return out;
}

// The code point at text[i] of clean text, with i moved past it.
inline uint32_t nextPoint(const std::string& text, size_t& i)
{
    unsigned char lead = static_cast<unsigned char>(text[i]);
    size_t length = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    uint32_t point = length == 1 ? lead : length == 2 ? lead & 0x1f : length == 3 ? lead & 0x0f : lead & 0x07;
    for (size_t k = 1; k < length && i + k < text.size(); ++k)
        point = (point << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3f);
    i = std::min(text.size(), i + length);
    return point;
}

// Whether point sticks to the one before it: combining marks, joiners, variation selectors, skin
// tones and tag characters.
inline bool joinsBefore(uint32_t point)
{
    return (point >= 0x300 && point < 0x370) || (point >= 0x1ab0 && point < 0x1b00) || (point >= 0x1dc0 && point < 0x1e00)
        || (point >= 0x20d0 && point < 0x2100) || (point >= 0xfe00 && point < 0xfe10) || (point >= 0xfe20 && point < 0xfe30)
        || point == 0x200c || point == 0x200d || (point >= 0x1f3fb && point < 0x1f400) || (point >= 0xe0020 && point < 0xe0080)
        || (point >= 0xe0100 && point < 0xe01f0);
}

// Where the cluster that starts at text[i] ends: a code point, what joins it, and after a zero
// width joiner the next one too. At most kClusterMost code points, so a pile of marks still breaks.
inline size_t clusterEnd(const std::string& text, size_t i)
{
    size_t at = i;
    nextPoint(text, at);
    bool joined = false;
    for (int count = 1; at < text.size() && count < ChatText::kClusterMost; ++count) {
        size_t next = at;
        uint32_t point = nextPoint(text, next);
        if (!joined && !joinsBefore(point))
            break;
        joined = point == 0x200d;
        at = next;
    }
    return at;
}

// How many code points clean text has.
inline size_t countPoints(const std::string& text)
{
    size_t count = 0;
    for (size_t i = 0; i < text.size(); ++i)
        count += (static_cast<unsigned char>(text[i]) & 0xc0) != 0x80;
    return count;
}

inline double luminance(uint32_t rgb)
{
    auto channel = [](uint32_t value) {
        double c = value / 255.0;
        return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel((rgb >> 16) & 0xff) + 0.7152 * channel((rgb >> 8) & 0xff) + 0.0722 * channel(rgb & 0xff);
}

// rgb mixed toward white until it reads on the chat's background: a contrast of 4.5 or more.
inline uint32_t readableNameColor(uint32_t rgb)
{
    double back = luminance(ChatText::kBackground);
    for (int step = 0; step < 10 && (luminance(rgb) + 0.05) / (back + 0.05) < 4.5; ++step) {
        uint32_t r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;
        r += (255 - r + 4) / 5;
        g += (255 - g + 4) / 5;
        b += (255 - b + 4) / 5;
        rgb = (std::min(r, 255u) << 16) | (std::min(g, 255u) << 8) | std::min(b, 255u);
    }
    return rgb;
}

// Twitch's colors for a user who never picked one, the same one every time for a login.
inline uint32_t fallbackNameColor(const std::string& login)
{
    static const uint32_t kColors[] = { 0xff0000, 0x0000ff, 0x008000, 0xb22222, 0xff7f50, 0x9acd32, 0xff4500, 0x2e8b57,
        0xdaa520, 0xd2691e, 0x5f9ea0, 0x1e90ff, 0xff69b4, 0x8a2be2, 0x00ff7f };
    uint32_t hash = 2166136261u;
    for (unsigned char c : login)
        hash = (hash ^ c) * 16777619u;
    return kColors[hash % (sizeof(kColors) / sizeof(kColors[0]))];
}

namespace ChatTextDetail {

class Rows {
public:
    Rows(ChatLine& line, double width)
        : m_line(line)
        , m_width(width)
    {
        m_line.rows.assign(1, { });
    }

    double x() const { return m_x; }
    bool rowStart() const { return m_x <= m_start; }
    double room() const { return m_width - m_x; }
    double rowWidth() const { return m_width - ChatText::kIndent; }

    void newRow()
    {
        m_line.rows.push_back({ });
        m_x = m_start = ChatText::kIndent;
    }

    void put(ChatPiece::Kind kind, size_t start, size_t length, double width, uint8_t badge = 0, uint16_t emote = 0)
    {
        auto& pieces = m_line.rows.back().pieces;
        // Text right after text on the same row joins it, the spaces between included.
        if (kind == ChatPiece::Kind::Text && !pieces.empty() && pieces.back().kind == ChatPiece::Kind::Text) {
            ChatPiece& last = pieces.back();
            last.length = static_cast<uint16_t>(start + length - last.start);
            last.width = static_cast<float>(m_x + width - last.x);
        } else {
            ChatPiece piece;
            piece.kind = kind;
            piece.badge = badge;
            piece.start = static_cast<uint16_t>(start);
            piece.length = static_cast<uint16_t>(length);
            piece.emote = emote;
            piece.x = static_cast<float>(m_x);
            piece.width = static_cast<float>(width);
            pieces.push_back(piece);
        }
        m_x += width;
    }

    void skip(double width) { m_x += width; }

private:
    ChatLine& m_line;
    double m_width;
    double m_x { 0 };
    double m_start { 0 };
};

} // namespace ChatTextDetail

// Which of line's emotes have a picture now, as an FNV-style hash of their indexes. Two layouts
// of a line differ only when this does, or the width.
inline uint32_t chatPictures(const ChatLine& line)
{
    uint32_t bits = 0;
    for (size_t i = 0; i < line.emotes.size(); ++i) {
        if (EmoteImages::get(line.emotes[i].id))
            bits = (bits ^ static_cast<uint32_t>(i + 1)) * 16777619u;
    }
    return bits;
}

// How many times layoutChatLine has run, for the tests to read.
inline unsigned& chatLayoutCount()
{
    static unsigned count = 0;
    return count;
}

// Whether line's rows were made for another width or other pictures than these.
inline bool chatLineStale(const ChatLine& line, double width)
{
    return line.laidWidth != static_cast<float>(width) || line.laidPictures != chatPictures(line);
}

// The width an emote takes: its picture once EmoteImages has one, else its name in a chip.
inline double emoteWidth(const ChatLine& line, const ChatEmote& emote, const ChatMeasure& measure)
{
    if (EmoteImages::get(emote.id))
        return ChatText::kEmoteImage;
    return measure(line.text.data() + emote.start, emote.end - emote.start, ChatFont::Chip) + 2 * ChatText::kChipPad;
}

// Lays line out into rows that fit width and sets its rows and height. line's text, name and
// emotes are clean and in order, as ChatMessages.h makes them.
inline void layoutChatLine(ChatLine& line, double width, const ChatMeasure& measure)
{
    using Kind = ChatPiece::Kind;
    ++chatLayoutCount();
    line.laidWidth = static_cast<float>(width);
    line.laidPictures = chatPictures(line);
    ChatTextDetail::Rows rows(line, width);
    if (line.first) {
        rows.put(Kind::FirstTag, 0, 0, measure(ChatText::kFirstTag, strlen(ChatText::kFirstTag), ChatFont::Small) + 2 * ChatText::kFirstTagPad);
        rows.skip(ChatText::kBadgeGap + 2);
    }
    if (!line.badgeUrls.empty()) {
        for (size_t i = 0; i < line.badgeUrls.size(); ++i) {
            rows.put(Kind::Badge, 0, 0, ChatText::kBadge, 0, static_cast<uint16_t>(i));
            rows.skip(ChatText::kBadgeGap);
        }
    } else {
        for (uint8_t badge : { kBadgeBroadcaster, kBadgeModerator, kBadgeVip, kBadgeSubscriber }) {
            if (line.badges & badge) {
                rows.put(Kind::Badge, 0, 0, ChatText::kBadge, badge);
                rows.skip(ChatText::kBadgeGap);
            }
        }
    }
    double space = measure(" ", 1, ChatFont::Regular);
    double nameWidth = measure(line.name.data(), line.name.size(), ChatFont::Bold);
    // A name too long for a row is cut where it's drawn.
    double nameRoom = std::max(0.0, rows.room() - 2 * space);
    rows.put(Kind::Name, 0, line.name.size(), std::min(nameWidth, nameRoom), nameWidth > nameRoom);
    if (line.action)
        rows.skip(space);
    else
        rows.skip(measure(ChatText::kColon, 2, ChatFont::Regular));

    if (line.deleted) {
        double deletedWidth = measure(ChatText::kDeleted, strlen(ChatText::kDeleted), ChatFont::Regular);
        if (deletedWidth > rows.room())
            rows.newRow();
        rows.put(Kind::Deleted, 0, 0, std::min(deletedWidth, rows.room()));
    } else {
        const std::string& text = line.text;
        size_t emote = 0;
        bool spaced = false;
        size_t i = 0;
        while (i < text.size()) {
            if (emote < line.emotes.size() && line.emotes[emote].start <= i) {
                const ChatEmote& e = line.emotes[emote];
                double full = emoteWidth(line, e, measure);
                double w = std::min(full, rows.rowWidth());
                double needed = (spaced && !rows.rowStart() ? space : 0) + w;
                if (needed > rows.room() && !rows.rowStart())
                    rows.newRow();
                else if (spaced && !rows.rowStart())
                    rows.skip(space);
                rows.put(Kind::Emote, e.start, e.end - e.start, w, full > w, static_cast<uint16_t>(emote));
                i = e.end;
                ++emote;
                spaced = false;
                continue;
            }
            if (text[i] == ' ') {
                spaced = true;
                ++i;
                continue;
            }
            size_t end = text.find(' ', i);
            if (end == std::string::npos)
                end = text.size();
            if (emote < line.emotes.size())
                end = std::min<size_t>(end, line.emotes[emote].start);
            double w = measure(text.data() + i, end - i, ChatFont::Regular);
            double gap = spaced && !rows.rowStart() ? space : 0;
            if (gap + w <= rows.room()) {
                rows.skip(gap);
                rows.put(Kind::Text, i, end - i, w);
            } else if (w <= rows.rowWidth()) {
                rows.newRow();
                rows.put(Kind::Text, i, end - i, w);
            } else {
                // Too wide for any row: cluster by cluster.
                if (gap && gap < rows.room())
                    rows.skip(gap);
                for (size_t at = i; at < end;) {
                    size_t next = std::min(clusterEnd(text, at), end);
                    double cw = measure(text.data() + at, next - at, ChatFont::Regular);
                    if (cw > rows.room() && !rows.rowStart())
                        rows.newRow();
                    rows.put(Kind::Text, at, next - at, std::min(cw, rows.room()));
                    at = next;
                }
            }
            spaced = false;
            i = end;
        }
    }
    size_t height = line.rows.size() * ChatText::kPitch + (line.reply ? ChatText::kReplyHeight : 0);
    line.height = static_cast<uint16_t>(std::min<size_t>(height, 60000));
}

// A line's rows at a width other than the log's, for the compose screen with the video on its right.
// Entries go by the line's serial, which changes with the line, and are made again for another width
// or other pictures. begin() empties the table once it holds more than kMost, so it stays a few
// screens of lines; references from get() last until the next begin().
class ChatNarrowLayout {
public:
    static constexpr size_t kMost = 64;

    struct Entry {
        std::vector<ChatRow> rows;
        uint16_t height { 0 };
        float width { 0 };
        uint32_t pictures { 0 };
    };

    void begin()
    {
        if (m_entries.size() > kMost)
            m_entries.clear();
    }

    const Entry& get(const ChatLine& line, double width, const ChatMeasure& measure)
    {
        Entry& entry = m_entries[line.serial];
        if (entry.rows.empty() || entry.width != static_cast<float>(width) || entry.pictures != chatPictures(line)) {
            ChatLine copy = line;
            layoutChatLine(copy, width, measure);
            entry.rows = std::move(copy.rows);
            entry.height = copy.height;
            entry.width = static_cast<float>(width);
            entry.pictures = copy.laidPictures;
        }
        return entry;
    }

    size_t size() const { return m_entries.size(); }

private:
    std::unordered_map<uint32_t, Entry> m_entries;
};

} // namespace TwitchTV
