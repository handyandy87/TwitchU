// The compose screen's emote grid as a model, with no drawing so the Mac can test it: the page's
// Global and Channel lists from wiiu.chat.emotes(), the Recent list from the SD card, the tab row,
// the grid's scrolling, and what a tap on a tile puts in the message.

#pragma once

#include "ChatJSON.h"
#include "ChatLayout.h"
#include "EmoteImages.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace TwitchTV {

struct Emote {
    std::string id;
    std::string name;
    std::string set;
    std::string owner;
    std::string type;
};

// Where the grid goes on the 854x480 GamePad, above the keys at kKeysTop. 52 px tiles on a 60 px
// pitch, 14 across and 3 down in view.
namespace EmoteLayout {
constexpr int kTabHeight = 46;
constexpr ChatRect kTabs[] = { { 8, 2, 128, 42 }, { 142, 2, 128, 42 }, { 276, 2, 128, 42 } };
constexpr ChatRect kAbc { 738, 2, 108, 42 };
// The stream's video while the grid shows, since the tiles cover the chat view's slot: 16:9 at
// the tabs' height, 6 px left of ABC.
constexpr ChatRect kVideo { kAbc.x - 6 - kAbc.height * 16 / 9, kAbc.y, kAbc.height * 16 / 9, kAbc.height };
constexpr int kPitch = 60;
constexpr int kTile = 52;
constexpr int kColumns = 14;
constexpr int kRows = 3;
constexpr int kLeft = (ChatLayout::kWidth - kColumns * kPitch) / 2;
constexpr int kTop = ChatLayout::kKeysTop - kRows * kPitch;
constexpr ChatRect kGrid { kLeft, kTop, kColumns * kPitch, kRows * kPitch };
// A finger has to move this far before it scrolls instead of picking.
constexpr int kSlop = 12;
// The message's length limit, in code points, as the chat box counts.
constexpr int kMaxLength = ChatLayout::kMaxLength;
} // namespace EmoteLayout

// The right stick on the grid. Past the dead zone the speed follows the push to the power of
// kCurve, up to kMaxPx grid pixels a 60 Hz frame, the pixels a drag moves the rows by. Held all
// the way over for kRampAfterFrames, the speed climbs to kRampMost times over kRampFrames.
namespace EmoteStick {
constexpr double kDeadZone = 0.2;
constexpr double kCurve = 1.5;
constexpr double kMaxPx = 16;
constexpr double kFull = 0.95;
constexpr double kRampAfterFrames = 30;
constexpr double kRampFrames = 60;
constexpr double kRampMost = 3;

// Grid pixels a 60 Hz frame for a stick at y, up positive, held all the way over for heldFrames.
// Positive scrolls up, toward the first row.
inline double speed(double y, double heldFrames)
{
    double push = std::min(std::abs(y), 1.0);
    if (push <= kDeadZone)
        return 0;
    double shaped = std::pow((push - kDeadZone) / (1 - kDeadZone), kCurve);
    double ramp = 1 + (kRampMost - 1) * std::clamp((heldFrames - kRampAfterFrames) / kRampFrames, 0.0, 1.0);
    return (y > 0 ? 1 : -1) * shaped * kMaxPx * ramp;
}
} // namespace EmoteStick

// Code points in UTF-8 text.
inline size_t codePoints(const std::string& text)
{
    size_t count = 0;
    for (char c : text)
        count += (static_cast<unsigned char>(c) & 0xc0) != 0x80;
    return count;
}

// What a tap on name adds to draft: a space first unless the draft is empty or ends in one, then
// the name and a space. Empty when the result would run past most.
inline std::string emotePaste(const std::string& draft, const std::string& name, size_t most = EmoteLayout::kMaxLength)
{
    if (name.empty())
        return { };
    std::string text = (draft.empty() || draft.back() == ' ' ? "" : " ") + name + " ";
    if (codePoints(draft) + codePoints(text) > most)
        return { };
    return text;
}

// The emotes picked last, newest first, as id and name. The SD card keeps them as one
// "id<TAB>name" line each, and nothing else.
class EmoteRecent {
public:
    static constexpr size_t kMost = 24;
    static constexpr size_t kLongest = 64;

    const std::vector<Emote>& list() const { return m_list; }

    // Puts id at the front, once.
    void add(const std::string& id, const std::string& name)
    {
        if (!emoteIdOk(id) || !fits(name))
            return;
        m_list.erase(std::remove_if(m_list.begin(), m_list.end(), [&](const Emote& e) { return e.id == id; }), m_list.end());
        m_list.insert(m_list.begin(), Emote { id, name, { }, { }, { } });
        if (m_list.size() > kMost)
            m_list.resize(kMost);
    }

    std::string text() const
    {
        std::string out;
        for (auto& e : m_list)
            out += e.id + "\t" + e.name + "\n";
        return out;
    }

    // The file's text. Lines that don't read are skipped, and past kMost are dropped.
    void read(const std::string& text)
    {
        m_list.clear();
        size_t at = 0;
        while (at < text.size() && m_list.size() < kMost) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos)
                end = text.size();
            std::string line = text.substr(at, end - at);
            at = end + 1;
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            size_t tab = line.find('\t');
            if (tab == std::string::npos)
                continue;
            std::string id = line.substr(0, tab);
            std::string name = line.substr(tab + 1);
            bool seen = std::any_of(m_list.begin(), m_list.end(), [&](const Emote& e) { return e.id == id; });
            if (!seen && emoteIdOk(id) && fits(name))
                m_list.push_back(Emote { id, name, { }, { }, { } });
        }
    }

    // A name: 1 to kLongest bytes, no control characters. An id has to pass emoteIdOk().
    static bool fits(const std::string& s)
    {
        if (s.empty() || s.size() > kLongest)
            return false;
        return std::none_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
    }

private:
    std::vector<Emote> m_list;
};

// wiiu.chat.emotes()'s JSON: { list, emotes: [ { id, name, set, owner, type } ], reason }. False
// for anything that doesn't read. An id has to be letters, digits and _, so it can name a file.
inline bool parseEmoteList(const std::string& s, std::string& list, std::vector<Emote>& emotes, std::string& reason)
{
    using namespace ChatJSON;
    list.clear();
    emotes.clear();
    reason.clear();
    size_t i = 0;
    skipSpace(s, i);
    if (i >= s.size() || s[i] != '{')
        return false;
    ++i;
    while (true) {
        skipSpace(s, i);
        if (i < s.size() && s[i] == '}')
            break;
        std::string key;
        if (!string(s, i, key))
            return false;
        skipSpace(s, i);
        if (i >= s.size() || s[i] != ':')
            return false;
        ++i;
        skipSpace(s, i);
        if (key == "emotes" && i < s.size() && s[i] == '[') {
            ++i;
            while (true) {
                skipSpace(s, i);
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    break;
                }
                if (i >= s.size() || s[i] != '{')
                    return false;
                ++i;
                Emote e;
                while (true) {
                    skipSpace(s, i);
                    if (i < s.size() && s[i] == '}') {
                        ++i;
                        break;
                    }
                    std::string field, value;
                    if (!string(s, i, field))
                        return false;
                    skipSpace(s, i);
                    if (i >= s.size() || s[i] != ':')
                        return false;
                    ++i;
                    skipSpace(s, i);
                    if (i < s.size() && s[i] == '"') {
                        if (!string(s, i, value))
                            return false;
                        if (field == "id")
                            e.id = value;
                        else if (field == "name")
                            e.name = value;
                        else if (field == "set")
                            e.set = value;
                        else if (field == "owner")
                            e.owner = value;
                        else if (field == "type")
                            e.type = value;
                    } else if (!skipValue(s, i))
                        return false;
                    skipSpace(s, i);
                    if (i < s.size() && s[i] == ',')
                        ++i;
                }
                if (emoteIdOk(e.id) && EmoteRecent::fits(e.name) && e.name.find(' ') == std::string::npos)
                    emotes.push_back(std::move(e));
                skipSpace(s, i);
                if (i < s.size() && s[i] == ',')
                    ++i;
            }
        } else if (i < s.size() && s[i] == '"') {
            std::string value;
            if (!string(s, i, value))
                return false;
            if (key == "list")
                list = value;
            else if (key == "reason")
                reason = value;
        } else if (!skipValue(s, i))
            return false;
        skipSpace(s, i);
        if (i < s.size() && s[i] == ',')
            ++i;
        else if (i >= s.size() || s[i] != '}')
            return false;
    }
    return list == "global" || list == "channel";
}

// The grid itself: which tab shows, how far it's scrolled, and the finger on it.
class EmotePicker {
public:
    enum class Tab {
        Recent,
        Channel,
        Global,
    };
    static constexpr int kTabCount = 3;
    // What a touch did.
    enum class Touch {
        Nothing,
        // A tab or the scroll moved: draw again.
        Changed,
        // ABC: back to the text.
        Close,
        // A tile: picked() is its emote.
        Picked,
    };

    bool open() const { return m_open; }
    Tab tab() const { return m_tab; }
    double offset() const { return m_offset; }
    const Emote& picked() const { return m_picked; }
    EmoteRecent& recent() { return m_recent; }
    const EmoteRecent& recent() const { return m_recent; }

    const std::vector<Emote>& shown() const { return listOf(m_tab); }
    const std::vector<Emote>& listOf(Tab tab) const
    {
        switch (tab) {
        case Tab::Recent: return m_recent.list();
        case Tab::Channel: return m_channel;
        case Tab::Global: break;
        }
        return m_global;
    }
    // Whether the page has answered for the tab, and its reason when the list came empty.
    bool arrived(Tab tab) const { return tab == Tab::Recent || (tab == Tab::Channel ? m_channelIn : m_globalIn); }
    const std::string& reason(Tab tab) const { return tab == Tab::Channel ? m_channelReason : m_globalReason; }
    size_t count(Tab tab) const
    {
        return tab == Tab::Recent ? m_recent.list().size() : tab == Tab::Channel ? m_channel.size() : m_global.size();
    }

    // wiiu.chat.emotes()'s JSON. False when it didn't read.
    bool list(const std::string& json)
    {
        std::string which, reason;
        std::vector<Emote> emotes;
        if (!parseEmoteList(json, which, emotes, reason))
            return false;
        bool channel = which == "channel";
        (channel ? m_channel : m_global) = std::move(emotes);
        (channel ? m_channelReason : m_globalReason) = reason;
        (channel ? m_channelIn : m_globalIn) = true;
        clamp();
        return true;
    }

    // Another channel: its list hasn't come yet.
    void channelLeft()
    {
        m_channel.clear();
        m_channelReason.clear();
        m_channelIn = false;
        clamp();
    }

    // Opens on the tab it showed last since reset(), with its scroll. The first time, on Recent
    // when it has any, else Channel when it has any, else Global.
    void show()
    {
        m_open = true;
        m_down = false;
        if (m_shown)
            return;
        m_shown = true;
        m_tab = !m_recent.list().empty() ? Tab::Recent : !m_channel.empty() ? Tab::Channel : Tab::Global;
        m_offset = 0;
    }
    void hide()
    {
        m_open = false;
        m_down = false;
    }
    // The emote a chat message names, from the Channel and Global lists and Recent: the one with
    // id, or for an id cut to cut characters, the one whose id starts with it, else the one named
    // name. Null when there's none.
    const Emote* find(const std::string& id, const std::string& name, size_t cut) const
    {
        bool cutShort = id.size() == cut;
        const Emote* named = nullptr;
        for (const auto* list : { &m_channel, &m_global, &m_recent.list() }) {
            for (const Emote& e : *list) {
                if (e.id == id || (cutShort && e.id.size() > cut && !e.id.compare(0, cut, id)))
                    return &e;
                if (cutShort && !named && e.name == name)
                    named = &e;
            }
        }
        return named;
    }

    // The keys closed: the next show() picks its tab afresh.
    void reset()
    {
        hide();
        m_shown = false;
    }

    // Rows in the tab's list, and how far down it can scroll.
    int rows() const { return static_cast<int>((shown().size() + EmoteLayout::kColumns - 1) / EmoteLayout::kColumns); }
    double scrollMost() const { return std::max(0, rows() * EmoteLayout::kPitch - EmoteLayout::kGrid.height); }

    // The right stick at y for frames 60 Hz frames, by EmoteStick. A finger on the grid wins. True
    // when the rows moved.
    bool stick(double y, double frames)
    {
        if (m_down || std::abs(y) <= EmoteStick::kDeadZone) {
            m_stickHeld = 0;
            return false;
        }
        m_stickHeld = std::abs(y) >= EmoteStick::kFull ? m_stickHeld + frames : 0;
        double before = m_offset;
        m_offset = std::clamp(m_offset - EmoteStick::speed(y, m_stickHeld) * frames, 0.0, scrollMost());
        return m_offset != before;
    }
    // The stick let go or the grid closed: the ramp starts over.
    void stickReleased() { m_stickHeld = 0; }

    // The tile at x, y in the grid as it's scrolled, or -1 for none: a gap between tiles is none.
    bool dragging() const { return m_dragging; }

    int tileAt(int x, int y) const
    {
        using namespace EmoteLayout;
        if (!kGrid.contains(x, y))
            return -1;
        int cx = x - kLeft;
        int cy = static_cast<int>(y - kTop + m_offset);
        int inset = (kPitch - kTile) / 2;
        if (cx % kPitch < inset || cx % kPitch >= inset + kTile || cy % kPitch < inset || cy % kPitch >= inset + kTile)
            return -1;
        size_t index = static_cast<size_t>(cy / kPitch) * kColumns + static_cast<size_t>(cx / kPitch);
        return index < shown().size() ? static_cast<int>(index) : -1;
    }

    Touch touchDown(int x, int y)
    {
        using namespace EmoteLayout;
        m_down = false;
        if (kAbc.contains(x, y))
            return Touch::Close;
        for (int t = 0; t < kTabCount; ++t) {
            if (kTabs[t].contains(x, y)) {
                if (m_tab == static_cast<Tab>(t))
                    return Touch::Nothing;
                m_tab = static_cast<Tab>(t);
                m_offset = 0;
                return Touch::Changed;
            }
        }
        if (!kGrid.contains(x, y))
            return Touch::Nothing;
        m_down = true;
        m_dragging = false;
        m_downX = x;
        m_downY = y;
        m_downOffset = m_offset;
        return Touch::Nothing;
    }

    Touch touchMove(int, int y)
    {
        if (!m_down)
            return Touch::Nothing;
        if (!m_dragging && std::abs(y - m_downY) <= EmoteLayout::kSlop)
            return Touch::Nothing;
        m_dragging = true;
        double before = m_offset;
        m_offset = std::clamp(m_downOffset - (y - m_downY), 0.0, scrollMost());
        return m_offset != before ? Touch::Changed : Touch::Nothing;
    }

    // A lift where the finger went down on a tile, with no scroll in between, picks it.
    Touch touchUp()
    {
        bool tap = m_down && !m_dragging;
        m_down = false;
        m_dragging = false;
        if (!tap)
            return Touch::Nothing;
        int tile = tileAt(m_downX, m_downY);
        if (tile < 0)
            return Touch::Nothing;
        m_picked = shown()[static_cast<size_t>(tile)];
        return Touch::Picked;
    }

private:
    void clamp() { m_offset = std::clamp(m_offset, 0.0, scrollMost()); }

    bool m_open { false };
    bool m_shown { false };
    Tab m_tab { Tab::Recent };
    double m_offset { 0 };
    std::vector<Emote> m_global;
    std::vector<Emote> m_channel;
    std::string m_globalReason;
    std::string m_channelReason;
    bool m_globalIn { false };
    bool m_channelIn { false };
    EmoteRecent m_recent;
    Emote m_picked;
    bool m_down { false };
    bool m_dragging { false };
    int m_downX { 0 };
    int m_downY { 0 };
    double m_downOffset { 0 };
    double m_stickHeld { 0 };
};

} // namespace TwitchTV
