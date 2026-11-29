// The chat view's video slot: where it goes and what moves around it (ChatLayout.h), and when it
// shows (ChatPip.h), the way EngineThread.cpp drives it once a loop.
//
//   make chat-test

#include "ChatLayout.h"
#include "ChatPip.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace TwitchTV;
using namespace ChatLayout;

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++failures;
}

static bool overlaps(const ChatRect& a, const ChatRect& b)
{
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

static void layout()
{
    check(kPreview.width == 192 && kPreview.height == 108, "the video is 192x108");
    check(kPreview.x == 654 && kPreview.y == 6, "at 654,6");
    check(kPreview.width * 9 == kPreview.height * 16, "16:9");
    check(kPreview.y == kPreviewPad && kTopHeight - kPreview.y - kPreview.height == kPreviewPad, "6 px over and under it");
    check(kWidth - kPreview.x - kPreview.width == kPreviewRight, "kPreviewRight right of it");
    check(kBack.x + kBack.width + 6 == kPreview.x && kBack.x > kAvatar.x + kAvatar.width, "the back button 6 px left of the video");
    check(kBack.y == kPreview.y && kBack.height == kPreview.height, "the back button as tall as the video");
    check(kBack.width >= 56 && kBack.width < 80, "the back button narrow, and still a 56 px target");
    check(!overlaps(kBack, kPreview) && !overlaps(kAvatar, kBack), "nothing on the top overlaps");
    check(kPreview.width >= 170, "at least 170 px wide");
    check(kTopHeight <= 120 && kTopHeight >= 100, "the top grew to at most 120 px and never shrank");
    ChatRect old = previewRect(100);
    check(old.width < 170, "a 100 px top would leave it under 170 px wide, which is why the top grew");
    check(kInfoRight + 12 == kBack.x, "the info column ends 12 px left of the back button");
    // The second line is the stream's title with 16 px type on a baseline kInfoLine2 down the block, its
    // middle 5 px above the baseline, and a state with no title keeps the slot, so the picture stays put.
    // Live, offline, VOD and a name that wraps or ellipsizes only change the text in the slot.
    int line2Center = kInfoTop + kInfoLine2 - 5;
    check(std::abs(kAvatar.y + kAvatar.height / 2 - line2Center) <= 1, "the picture's center on the second line's center, within 1 px");
    check(kAvatar.y >= 0 && kAvatar.y + kAvatar.height <= kTopHeight, "the picture inside the top");
    check(kAvatar.width == 64 && kAvatar.height == 64, "the picture still 64 px");
    check(kInfoTop * 2 + 84 == kTopHeight && kInfoLeft == 88, "the text block did not move");
    check(kAvatarTouch.width >= 56 && kAvatarTouch.height >= 56, "the picture's touch area is at least 56 px");
    check(kAvatarTouch.x + kAvatarTouch.width <= kInfoLeft && !overlaps(kAvatarTouch, kBack), "the touch area stays off the text and the back button");
    check(kInfoTop * 2 + 84 == kTopHeight, "the info column centered on the top");
    check(kInfoRight - kInfoLeft >= 380, "the info column keeps at least 380 px");
    check(kChatTop == kTopHeight + 4 && kChatBottom - kChatTop >= 13 * kChatPitch, "the chat view still holds 13 whole lines");
    printf("top: info column %d px, video %dx%d at %d, back button %dx%d at %d\n", kInfoRight - kInfoLeft, kPreview.width, kPreview.height, kPreview.x, kBack.width,
        kBack.height, kBack.x);
    printf("chat view: %d px of chat, %.2f lines at %d px\n", kChatBottom - kChatTop, (kChatBottom - kChatTop) / double(kChatPitch), kChatPitch);
}

static void states()
{
    ChatPip::Inputs in;
    in.chatView = true;
    in.live = true;
    double now = 0;
    auto tick = [&](ChatPip& pip, bool picture) {
        now += 33;
        if (picture)
            in.tvPictures += 2;
        return pip.update(in, now);
    };

    {
        ChatPip pip(false);
        tick(pip, true);
        check(!pip.shown() && std::string(pip.why()) == "TWITCH_CHAT_PIP=0", "TWITCH_CHAT_PIP=0 leaves the stand-in");
    }
    in.tvPictures = 0;
    ChatPip pip(true);
    check(!pip.shown(), "off to begin with");
    check(!tick(pip, false) && !pip.shown(), "the first loop sees no new pictures, and stays off");
    check(tick(pip, true) && pip.shown() && pip.changes() == 1, "on with the TV's pictures coming");
    check(!tick(pip, true) && pip.shown(), "and stays on");

    // A quality switch or an ad's new rung: a gap under a second keeps it.
    for (int i = 0; i < 25; ++i)
        tick(pip, false);
    check(pip.shown(), "a gap of 825 ms keeps it");
    tick(pip, true);
    for (int i = 0; i < 31; ++i)
        tick(pip, false);
    check(!pip.shown() && std::string(pip.why()) == "no pictures on the TV", "a gap over a second puts the stand-in back");
    check(tick(pip, true) && pip.shown(), "pictures again, video again");

    in.chatView = false;
    check(tick(pip, true) && !pip.shown(), "off at once when the keys come up or the mirror comes back");
    in.chatView = true;
    check(tick(pip, true) && pip.shown(), "back on with the chat view");

    in.live = false;
    check(tick(pip, true) && !pip.shown() && std::string(pip.why()) == "the channel isn't live", "off when the channel goes offline, whatever plays");
    in.live = true;
    tick(pip, true);

    // HOME: off at once, no frames meanwhile, and back only once a new picture is drawn.
    in.foreground = false;
    check(tick(pip, false) && !pip.shown() && std::string(pip.why()) == "HOME has the foreground", "HOME takes it off at once");
    for (int i = 0; i < 100; ++i)
        tick(pip, false);
    in.foreground = true;
    check(!tick(pip, false) && !pip.shown(), "back from HOME it waits for the TV's next picture");
    check(tick(pip, true) && pip.shown(), "and comes on with it");

    // The player closing: the counter stops.
    for (int i = 0; i < 40; ++i)
        tick(pip, false);
    check(!pip.shown(), "the player gone, the stand-in back");
    check(pip.changes() == 10, "every change counted once");
}

int main()
{
    layout();
    states();
    if (failures) {
        printf("%d failed\n", failures);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
