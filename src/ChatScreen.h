// Draws GamePadChat's screen with cairo in Starshot's colors: the chat view, or the compose area
// above the keys while they're up (the keys themselves are swkbd's, drawn over the rest).

#pragma once

#include "GamePadChat.h"

namespace TwitchTV {

// Into pixels, 854x480 premultiplied ARGB32 in the CPU's byte order, stride bytes a row: the
// GamePad's overlay. Every pixel gets painted, opaque, except GamePadChat::videoRect() with video,
// which is left see-through for the GamePad's video box under it. Without video the
// slot holds the logo; the compose screen and the emote grid draw it in their free space
// (ChatLogo.h). Stores the measured header layout in chat for its touch targets.
void drawChatScreen(void* pixels, int stride, GamePadChat&, bool video = false);

// Reads the TwitchU logo (a PNG under 64 KB and 128 px a side) from path into the one surface the
// drawing keeps, replacing the last; nullptr drops it. False leaves none, and the chat view's
// stand-in draws its word instead. The drawing reads /vol/content/chat-logo.png on first need
// if this hasn't been called. Engine thread only.
bool loadChatLogo(const char* path);

// Widths in the chat screen's fonts, for laying out lines with ChatText.h. Engine thread only.
ChatMeasure chatMeasure();

} // namespace TwitchTV
