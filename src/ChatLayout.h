// Where the GamePad's chat screen puts things, 854x480, for GamePadChat.h, EmoteGrid.h and the
// drawing.

#pragma once

#include "ChatText.h"

#include <algorithm>
#include <cmath>

namespace TwitchTV {

struct ChatRect {
    int x;
    int y;
    int width;
    int height;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + width && py < y + height; }
};

// Where things go on the 854x480 GamePad. Touch targets are at least 56 px, except Share at 44 px.
namespace ChatLayout {
constexpr int kWidth = 854;
constexpr int kHeight = 480;
// Chat view: the divided top, its hairline at kTopHeight, the chat under it, the Send bar at the bottom.
constexpr int kTopHeight = 120;
// The stream's video on the top's right: 16:9, as tall as the top less kPreviewPad above and below,
// kPreviewRight in from the screen's edge, with the back button on its left.
constexpr int kPreviewPad = 6;
constexpr int kEdge = 8;
constexpr int kBackWidth = 56;
constexpr int kBackGap = 6;
constexpr int kPreviewRight = kEdge;
constexpr ChatRect previewRect(int topHeight)
{
    int height = topHeight - 2 * kPreviewPad;
    int width = height * 16 / 9;
    return { kWidth - kPreviewRight - width, (topHeight - height) / 2, width, height };
}
constexpr ChatRect kPreview = previewRect(kTopHeight);
// Back to the stream: a "<" alone, as tall as the video and kBackGap left of it.
constexpr ChatRect kBack { kPreview.x - kBackGap - kBackWidth, kPreview.y, kBackWidth, kPreview.height };
// The rest of the top: the info column's lines in an 84 px block from kInfoTop, centered on the
// top's height and running to 12 px left of the back button, and the picture, its center on the
// middle of the column's second line. That line is the stream's title, 16 px type with its baseline
// kInfoLine2 down the block, and the line keeps its place with no title, so the picture stays put.
constexpr int kInfoLeft = 88;
constexpr int kInfoTop = (kTopHeight - 84) / 2;
constexpr int kInfoLine2 = 42;
constexpr int kInfoLine2Center = kInfoTop + kInfoLine2 - 5;
constexpr ChatRect kAvatar { 12, kInfoLine2Center - 32, 64, 64 };
// The picture's touch area, 6 px more on every side so it is no smaller than the other buttons.
constexpr int kAvatarPad = 6;
constexpr ChatRect kAvatarTouch { kAvatar.x - kAvatarPad, kAvatar.y - kAvatarPad, kAvatar.width + 2 * kAvatarPad, kAvatar.height + 2 * kAvatarPad };
constexpr int kInfoRight = kBack.x - 12;
constexpr int kNameBaseline = kInfoTop + 16;
constexpr int kSubBaseline = kInfoTop + 66;

struct Header {
    bool shareOnName { false };
    double shareX { 0 };
    double shareY { 0 };
    double shareWidth { 0 };
    double shareHeight { 0 };
    double gameWidth { 0 };
    ChatRect shareTouch { 0, 0, 0, 0 };
};

// Widths are text advances, except nameRight, the last letter's ink edge. Ascents are the
// capital/ascender ink above the baseline, without descenders. Only the game gives up subline room.
inline Header header(double nameWidth, double nameRight, double gameWidth, double timeWidth,
    double viewersWidth, double pipeWidth, double nameAscent, double subAscent, bool share = true)
{
    Header out;
    double width = kInfoRight - kInfoLeft;
    out.shareOnName = share && std::max(nameWidth, nameRight + 12 + 20 * 19 / 17.8) <= width;
    out.shareHeight = share ? (out.shareOnName ? 20 : 16) : 0;
    out.shareWidth = out.shareHeight * 19 / 17.8;
    out.shareY = (out.shareOnName ? kNameBaseline - nameAscent / 2 : kSubBaseline - subAscent / 2) - out.shareHeight / 2;
    int parts = (timeWidth > 0) + (viewersWidth > 0) + (share && !out.shareOnName);
    double tail = timeWidth + viewersWidth + (out.shareOnName ? 0 : out.shareWidth);
    if (parts > 1)
        tail += (parts - 1) * pipeWidth;
    out.gameWidth = std::min(gameWidth, std::max(0.0, width - tail - (parts && gameWidth > 0 ? pipeWidth : 0)));
    if (!share)
        return out;
    out.shareX = out.shareOnName ? kInfoLeft + nameRight + 12
                               : kInfoLeft + out.gameWidth + tail - out.shareWidth + (out.gameWidth > 0 ? pipeWidth : 0);
    // Padding stops at the neighboring targets; the drawn icon stays in place.
    int left = std::max(kAvatarTouch.x + kAvatarTouch.width, static_cast<int>(std::floor(out.shareX + out.shareWidth / 2 - 22)));
    int right = std::min(kBack.x, static_cast<int>(std::ceil(out.shareX + out.shareWidth / 2 + 22)));
    int top = std::max(0, static_cast<int>(std::floor(out.shareY + out.shareHeight / 2 - 22)));
    int bottom = std::min(kTopHeight, static_cast<int>(std::ceil(out.shareY + out.shareHeight / 2 + 22)));
    out.shareTouch = { left, top, right - left, bottom - top };
    return out;
}

constexpr ChatRect kSendBar { 12, 420, 830, 56 };
constexpr int kChatLeft = 12;
constexpr int kChatTop = kTopHeight + 4;
constexpr int kChatBottom = 414;
constexpr int kChatWidth = kWidth - 2 * kChatLeft;
// 15 px chat text on a 21 px pitch.
constexpr int kChatText = ChatText::kText;
constexpr int kChatPitch = ChatText::kPitch;
// The scroll bar while the chat scrolls: an 8 px thumb 8 px in from the right, on a track 4 px
// inside the chat, no shorter than 64 px, the GamePad browser's own indicator sizes.
constexpr int kThumbWidth = 8;
constexpr int kThumbRight = 8;
constexpr int kThumbShortest = 64;
constexpr int kTrackTop = kChatTop + 4;
constexpr int kTrackHeight = kChatBottom - 4 - kTrackTop;
// The "New messages" pill, drawn 32 px tall in the middle of its 56 px touch area.
constexpr ChatRect kPill { 337, kChatBottom - 60, 180, 56 };
// Compose: the "Chatting in" bar, the last few lines, the compose box, the keys from kKeysTop down.
constexpr int kKeysTop = 230;
constexpr int kBarHeight = 28;
constexpr int kComposeLinesTop = kBarHeight + 2;
constexpr ChatRect kComposeBox { 8, 122, 838, 98 };
constexpr ChatRect kEmotes { 782, 158, 56, 56 };
constexpr int kComposeText = 17;
constexpr int kMaxLength = 500;
} // namespace ChatLayout

} // namespace TwitchTV
