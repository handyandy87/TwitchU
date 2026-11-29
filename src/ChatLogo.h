// Where the TwitchU logo goes on the GamePad's chat screen when the stream's video isn't in its
// slot: centered in the slot in the chat view, and in the free space the compose screen and the
// emote grid have. The drawing is ChatScreen.cpp's.

#pragma once

#include "ChatLayout.h"
#include "EmoteGrid.h"

#include <algorithm>

namespace TwitchTV {

namespace ChatLogo {

// Space kept around the logo in the slot, and in the cells under 60 px tall.
constexpr int kPad = 8;
constexpr int kSmallPad = 4;
constexpr int kSmallBelow = 60;
// Clear space between text and the logo.
constexpr int kGap = 16;

constexpr ChatRect kNone { 0, 0, 0, 0 };

constexpr bool empty(const ChatRect& r) { return r.width <= 0 || r.height <= 0; }

// The art, artWidth x artHeight, as large as it goes in area less pad on every side without
// stretching or growing past its own size, centered. Whole pixels, so the art lands on pixel
// edges: the half pixel of an odd margin goes right and down.
constexpr ChatRect fit(const ChatRect& area, int pad, int artWidth, int artHeight)
{
    int availWidth = area.width - 2 * pad;
    int availHeight = area.height - 2 * pad;
    if (availWidth <= 0 || availHeight <= 0 || artWidth <= 0 || artHeight <= 0)
        return kNone;
    int width = artWidth;
    int height = artHeight;
    if (width > availWidth || height > availHeight) {
        // The tighter side sets the scale; the other side follows it, rounded to the nearest pixel.
        if (availWidth * artHeight < availHeight * artWidth) {
            width = availWidth;
            height = std::max(1, (artHeight * availWidth + artWidth / 2) / artWidth);
        } else {
            height = availHeight;
            width = std::max(1, (artWidth * availHeight + artHeight / 2) / artHeight);
        }
        width = std::min(width, availWidth);
        height = std::min(height, availHeight);
    }
    return { area.x + (area.width - width) / 2, area.y + (area.height - height) / 2, width, height };
}

constexpr int padFor(const ChatRect& area) { return area.height < kSmallBelow ? kSmallPad : kPad; }

// The slot in the chat view.
constexpr ChatRect inSlot(int artWidth, int artHeight)
{
    return fit(ChatLayout::kPreview, kPad, artWidth, artHeight);
}

// Compose screen, keys up. linesRight is the right edge, in screen pixels, of the widest text on
// the visible chat lines; labelRight the right edge of the "Chatting in" label. Two places
// never hold text:
//   - the strip on the right of the chat lines, from linesRight + kGap to the slot's right
//     margin, as wide as the slot at most, from just under the bar to just over the compose box;
//   - the right end of the 28 px bar, in a 36 px cell, when the label ends 12 px before it.
// The one that gives the larger logo wins, the strip on a tie. Nothing if neither fits.
constexpr ChatRect composeStrip(int linesRight)
{
    using namespace ChatLayout;
    int right = kWidth - kPreviewRight;
    int left = std::max(linesRight + kGap, right - kPreview.width);
    int top = kComposeLinesTop;
    return { left, top, right - left, kComposeBox.y - 2 - top };
}
constexpr ChatRect composeBarCell(int labelRight)
{
    using namespace ChatLayout;
    constexpr int kCell = 36;
    int left = kWidth - kPreviewRight - kCell;
    if (left < labelRight + 12)
        return kNone;
    return { left, 0, kCell, kBarHeight };
}
constexpr ChatRect inCompose(int linesRight, int labelRight, int artWidth, int artHeight)
{
    ChatRect strip = composeStrip(linesRight);
    ChatRect a = fit(strip, padFor(strip), artWidth, artHeight);
    ChatRect cell = composeBarCell(labelRight);
    ChatRect c = fit(cell, padFor(cell), artWidth, artHeight);
    return c.height > a.height ? c : a;
}

// Emote grid: the gap in the tab bar between the last tab and ABC, or, while the "won't fit" note
// is up, what's right of its right edge.
constexpr ChatRect gridGap(int noteRight)
{
    using namespace EmoteLayout;
    constexpr ChatRect last = kTabs[EmotePicker::kTabCount - 1];
    int left = std::max(last.x + last.width + 6, noteRight + 12);
    return { left, last.y, kAbc.x - 6 - left, last.height };
}

} // namespace ChatLogo

} // namespace TwitchTV
