// The chat lines the GamePad's chat screen shows, oldest first, in a ring that keeps the newest
// kKeep. The page's chat fills it on the engine thread, which also draws it, so it has no lock.
// Each line carries its own layout, made when it comes in and again when its width or the pictures
// of its emotes change, so the ring is the layout cache.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace TwitchTV {

// The badges the chat screen draws a shape for.
enum ChatBadge : uint8_t {
    kBadgeBroadcaster = 1,
    kBadgeModerator = 2,
    kBadgeVip = 4,
    kBadgeSubscriber = 8,
};

// An emote in a line's text, as byte offsets, end not included.
struct ChatEmote {
    uint16_t start { 0 };
    uint16_t end { 0 };
    std::string id;
};

// One drawn piece of a laid out line, x from the chat column's left. start and length are bytes
// in the line's name or text, by kind. badge is the shape for a Badge, and for a Name or an Emote
// 1 when it was cut to fit its row, so the drawer measures only those.
struct ChatPiece {
    enum class Kind : uint8_t { FirstTag, Badge, Name, Text, Emote, Deleted };
    Kind kind { Kind::Text };
    uint8_t badge { 0 };
    uint16_t start { 0 };
    uint16_t length { 0 };
    uint16_t emote { 0 };
    float x { 0 };
    float width { 0 };
};

struct ChatRow {
    std::vector<ChatPiece> pieces;
};

struct ChatLine {
    // The sender's display name, drawn bold in color (0xRRGGBB), then the message, UTF-8.
    std::string name;
    uint32_t color { 0xb9a3e3 };
    std::string text;
    std::string id;
    std::string login;
    std::vector<ChatEmote> emotes;
    std::string replyName;
    std::string replyText;
    uint8_t badges { 0 };
    // The pictures of the badges the page resolved, in the order it listed them. When there are
    // any they're drawn in place of the badges' shapes.
    std::vector<std::string> badgeUrls;
    bool first { false };
    bool action { false };
    bool deleted { false };
    bool reply { false };

    // Set by layoutChatLine in ChatText.h: the rows and the height they take, reply row included,
    // the width they were laid out for, and which of the emotes had a picture then.
    std::vector<ChatRow> rows;
    uint16_t height { 0 };
    float laidWidth { 0 };
    uint32_t laidPictures { 0 };
    // Set by the log, new with every change to the line.
    uint32_t serial { 0 };

    // About what the line holds on the heap and in itself.
    size_t bytes() const
    {
        size_t total = sizeof(*this) + name.capacity() + text.capacity() + id.capacity() + login.capacity() + replyName.capacity()
            + replyText.capacity() + emotes.capacity() * sizeof(ChatEmote) + rows.capacity() * sizeof(ChatRow)
            + badgeUrls.capacity() * sizeof(std::string);
        for (auto& url : badgeUrls)
            total += url.capacity();
        for (auto& emote : emotes)
            total += emote.id.capacity();
        for (auto& row : rows)
            total += row.pieces.capacity() * sizeof(ChatPiece);
        return total;
    }
};

class ChatLog {
public:
    // 300 lines: what the chat screen scrolls back through.
    static constexpr size_t kKeep = 300;

    void add(ChatLine line)
    {
        line.serial = ++m_serial;
        m_height += line.height;
        if (m_lines.size() < kKeep)
            m_lines.push_back(std::move(line));
        else {
            m_height -= m_lines[m_first].height;
            m_lines[m_first] = std::move(line);
            m_first = (m_first + 1) % kKeep;
        }
        ++m_changes;
    }

    void clear()
    {
        m_lines.clear();
        m_first = 0;
        m_height = 0;
        ++m_changes;
    }

    size_t size() const { return m_lines.size(); }
    // 0 is the oldest kept.
    const ChatLine& at(size_t i) const { return m_lines[(m_first + i) % m_lines.size()]; }
    ChatLine& at(size_t i) { return m_lines[(m_first + i) % m_lines.size()]; }
    // Goes up with every add, change and clear, so a drawer can tell it has something new.
    uint32_t changes() const { return m_changes; }
    // Every line's height added up.
    long height() const { return m_height; }

    // After a change to at(i): the line gets a new serial and the total height follows its new
    // height.
    void changed(size_t i, uint16_t oldHeight)
    {
        ChatLine& line = at(i);
        line.serial = ++m_serial;
        m_height += static_cast<long>(line.height) - oldHeight;
        ++m_changes;
    }

    // What the lines hold, about.
    size_t bytes() const
    {
        size_t total = sizeof(*this) + (m_lines.capacity() - m_lines.size()) * sizeof(ChatLine);
        for (auto& line : m_lines)
            total += line.bytes();
        return total;
    }

private:
    std::vector<ChatLine> m_lines;
    size_t m_first { 0 };
    uint32_t m_changes { 0 };
    uint32_t m_serial { 0 };
    long m_height { 0 };
};

} // namespace TwitchTV
