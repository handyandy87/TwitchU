// Whether the chat screen's video slot shows the stream's video, as a state machine with no console
// calls so the Mac can test it. The video is the TV's own picture, drawn a second time in the
// GamePad's video box under the chat screen's image, so the slot holds nothing of its own: no
// decoder, no texture, no voice. It shows while the chat screen is up, composing too, the app has
// the foreground, the channel is live and the TV draws pictures; a gap in the TV's pictures shorter
// than kGapMs keeps it, so a quality switch doesn't blink the stand-in.
//
// EngineThread.cpp feeds it once a loop and does the rest in this order, so the hole in the image
// never shows over an empty box: going on, the box first, then the image with the hole; going off,
// the image without the hole, then the box off, and back to the mirror, the box off before the
// image goes. When the slot moves for the emote grid, the image with the new hole, then the box.

#pragma once

#include <cstdint>

namespace TwitchTV {

class ChatPip {
public:
    static constexpr double kGapMs = 1000;

    struct Inputs {
        // The chat screen is up, the chat view or compose: GamePadChat::videoSlot().
        bool chatView { false };
        bool foreground { true };
        bool live { false };
        // Present::Screen::videoFrames(true): it goes up with each frame that draws a picture on the TV.
        uint32_t tvPictures { 0 };
    };

    // TWITCH_CHAT_PIP=0 makes one that's always off.
    explicit ChatPip(bool on)
        : m_on(on)
    {
    }

    bool on() const { return m_on; }
    bool shown() const { return m_shown; }
    // Goes up each time shown() changes.
    uint32_t changes() const { return m_changes; }
    // Why it's off, for the log; empty while shown.
    const char* why() const { return m_why; }

    // Once a loop. True when shown() changed.
    bool update(const Inputs& in, double nowMs)
    {
        bool fresh = in.tvPictures != m_pictures;
        m_pictures = in.tvPictures;
        if (fresh)
            m_pictureAt = nowMs;
        const char* why = nullptr;
        if (!m_on)
            why = "TWITCH_CHAT_PIP=0";
        else if (!in.foreground)
            why = "HOME has the foreground";
        else if (!in.chatView)
            why = "the chat screen isn't up";
        else if (!in.live)
            why = "the channel isn't live";
        // Leaving HOME or coming back to the chat screen, a picture has to come first; once shown, a
        // short gap keeps it.
        else if (!fresh && !(m_shown && nowMs - m_pictureAt < kGapMs))
            why = "no pictures on the TV";
        bool shown = !why;
        m_why = why ? why : "";
        if (shown == m_shown)
            return false;
        m_shown = shown;
        ++m_changes;
        return true;
    }

private:
    bool m_on;
    bool m_shown { false };
    uint32_t m_changes { 0 };
    uint32_t m_pictures { 0 };
    double m_pictureAt { -1e9 };
    const char* m_why { "" };
};

} // namespace TwitchTV
