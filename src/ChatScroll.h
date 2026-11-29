// Where the chat view is scrolled to, as pixels up from the newest line, with no drawing so the
// Mac can test it. At 0 new lines scroll in. A finger on the chat holds the view still, and once
// it has moved kSlop it drags. Scrolled up, new lines push the offset up by their height so the
// view stays put, and they're counted for the "New messages" pill, which jumps back down.

#pragma once

#include <algorithm>
#include <cstdlib>

namespace TwitchTV {

class ChatScroll {
public:
    static constexpr int kSlop = 12;

    double offset() const { return m_offset; }
    bool atBottom() const { return m_offset <= 0 && !m_down; }
    bool down() const { return m_down; }
    bool dragging() const { return m_dragging; }
    // New lines since the view left the bottom.
    int unseen() const { return m_unseen; }
    bool pill() const { return m_offset > 0 && m_unseen > 0; }
    // Goes up with every change to what the view shows.
    unsigned changes() const { return m_changes; }

    // A finger down on the chat at y.
    void touchDown(int y)
    {
        m_down = true;
        m_dragging = false;
        m_downY = y;
        m_downOffset = m_offset;
        m_downAtBottom = m_offset <= 0;
    }

    // The finger moved to y. most is how far up the view can go.
    void touchMove(int y, double most)
    {
        if (!m_down)
            return;
        int moved = y - m_downY;
        if (!m_dragging && std::abs(moved) < kSlop)
            return;
        if (!m_dragging) {
            m_dragging = true;
            // The slop isn't part of the drag, so the lines don't jump when it starts.
            m_downY += moved > 0 ? kSlop : -kSlop;
            moved = y - m_downY;
        }
        set(m_downOffset + moved, most);
    }

    // The finger came up. True when it was a tap, not a drag.
    bool touchUp()
    {
        bool tap = m_down && !m_dragging;
        // A tap on the chat while it followed the newest line goes back to following it.
        if (tap && m_downAtBottom)
            set(0, 0);
        m_down = false;
        m_dragging = false;
        if (m_offset <= 0.5)
            jump();
        ++m_changes;
        return tap;
    }

    // Lines that came in, height pixels in all. most is how far up the view can go with them.
    void added(int lines, double height, double most)
    {
        if (!lines)
            return;
        if (m_offset > 0 || m_down) {
            m_unseen += lines;
            m_downOffset += height;
            set(m_offset + height, most);
        }
        ++m_changes;
    }

    // The log got cleared, or the view should show the newest again.
    void jump()
    {
        if (m_offset != 0 || m_unseen) {
            m_offset = 0;
            m_unseen = 0;
            ++m_changes;
        }
        m_downOffset = 0;
    }

    // The lines got fewer or shorter: most is how far up the view can go now.
    void clamp(double most) { set(m_offset, most); }

    // Moves the view by pixels, positive toward older lines, with no finger down.
    void scrollBy(double pixels, double most) { set(m_offset + pixels, most); }

private:
    void set(double offset, double most)
    {
        offset = std::max(0.0, std::min(offset, std::max(0.0, most)));
        if (offset != m_offset) {
            m_offset = offset;
            ++m_changes;
        }
        if (m_offset <= 0)
            m_unseen = 0;
    }

    double m_offset { 0 };
    double m_downOffset { 0 };
    int m_downY { 0 };
    int m_unseen { 0 };
    bool m_down { false };
    bool m_downAtBottom { false };
    bool m_dragging { false };
    unsigned m_changes { 0 };
};

// The scroll bar's thumb on a track trackHeight tall from trackTop, for a view view pixels tall over
// lines most pixels taller, scrolled offset up from the newest: its length is the view's share of
// all of it, no shorter than minimum, and at offset 0 it sits at the track's bottom.
struct ChatThumb {
    bool shown { false };
    double y { 0 };
    double length { 0 };
};

inline ChatThumb chatThumb(double offset, double most, double view, double trackTop, double trackHeight, double minimum)
{
    if (most <= 0 || view <= 0 || trackHeight <= 0)
        return { };
    double length = std::max(std::min(trackHeight * view / (most + view), trackHeight), std::min(minimum, trackHeight));
    double up = std::max(0.0, std::min(offset, most)) / most;
    return { true, trackTop + (trackHeight - length) * (1 - up), length };
}

// How the scroll bar fades, on the GamePad browser's ScrollIndicatorDrc timing: in over kFadeMs
// when the view scrolls, held kHoldMs after the last of it, then out over kFadeMs. Woken while
// fading out, it goes back in from as far as it had got.
class ChatScrollFade {
public:
    static constexpr double kFadeMs = 10 * 1000.0 / 60;
    static constexpr double kHoldMs = 1000;

    void wake(double now)
    {
        double shown = alpha(now);
        if (shown < 1)
            m_inFrom = now - shown * kFadeMs;
        m_last = now;
    }

    // 0 hidden to 1 shown, at now.
    double alpha(double now) const
    {
        if (m_last < 0)
            return 0;
        double in = std::max(0.0, std::min(1.0, (now - m_inFrom) / kFadeMs));
        double out = std::max(0.0, std::min(1.0, 1 - (now - m_last - kHoldMs) / kFadeMs));
        return std::min(in, out);
    }

private:
    double m_inFrom { 0 };
    double m_last { -1 };
};

} // namespace TwitchTV
