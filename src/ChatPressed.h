// The pressed look on the chat screen's touch controls: the control under a finger shrinks to 0.97 about its
// center and darkens, 60 ms in, and takes 120 ms back when the finger lifts or leaves. One control at a time, since
// the GamePad takes one touch point. The state is times, so the drawing asks for the amount it has right now.

#pragma once

#include "ChatLayout.h"

#include <algorithm>
#include <cstdint>

namespace TwitchTV {

class ChatPressed {
public:
    enum class Target { None, Back, Avatar, Share, SendBar, Pill, Emotes, Tab, Abc, Tile };

    static constexpr double kInMs = 60;
    static constexpr double kOutMs = 120;
    static constexpr double kScale = 0.97;
    // Share of the color taken away at full press.
    static constexpr double kDim = 0.3;

    // A finger went down on target (index picks the tab or tile), whose touch area is area.
    void down(Target target, int index, const ChatRect& area, double nowMs)
    {
        if (target == Target::None) {
            up(nowMs);
            return;
        }
        if (m_held && target == m_target && index == m_index)
            return;
        m_start = target == m_target && index == m_index ? amountAt(nowMs) : 0;
        m_target = target;
        m_index = index;
        m_area = area;
        m_held = true;
        m_since = nowMs;
    }

    // The finger lifted, left the control, or the touch turned into a scroll: the way back starts.
    void up(double nowMs)
    {
        if (m_target == Target::None || !m_held)
            return;
        m_start = amountAt(nowMs);
        m_held = false;
        m_since = nowMs;
    }

    // How far into the look target is, 0 at rest to 1 held.
    double amount(Target target, int index, double nowMs) const
    {
        return target == m_target && index == m_index ? amountAt(nowMs) : 0;
    }

    // True while the look is on its way in or out, so the screen draws a frame each time.
    bool animating(double nowMs) const { return m_target != Target::None && (m_held ? amountAt(nowMs) < 1 : amountAt(nowMs) > 0); }
    bool held() const { return m_held; }
    Target target() const { return m_target; }
    int index() const { return m_index; }
    const ChatRect& area() const { return m_area; }
    // Moves in or out of the look change what's drawn: the screen's change count follows this.
    uint32_t step(double nowMs) const { return static_cast<uint32_t>(amountAt(nowMs) * 16 + 0.5); }

    // The size factor and the color for an amount.
    static double scaleFor(double amount) { return 1 - (1 - kScale) * amount; }
    static uint32_t shade(uint32_t rgb, double amount)
    {
        double keep = 1 - kDim * amount;
        auto part = [&](int shift) { return static_cast<uint32_t>(((rgb >> shift) & 0xff) * keep + 0.5); };
        return (part(16) << 16) | (part(8) << 8) | part(0);
    }

private:
    double amountAt(double nowMs) const
    {
        double elapsed = std::max(0.0, nowMs - m_since);
        if (m_held)
            return std::min(1.0, m_start + elapsed / kInMs);
        return std::max(0.0, m_start - elapsed / kOutMs);
    }

    Target m_target { Target::None };
    int m_index { 0 };
    ChatRect m_area { 0, 0, 0, 0 };
    bool m_held { false };
    double m_start { 0 };
    double m_since { 0 };
};

} // namespace TwitchTV
