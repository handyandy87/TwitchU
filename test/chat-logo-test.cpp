// Where the TwitchU logo goes (ChatLogo.h): centered with its padding in the chat view's slot, never
// stretched or grown, and in the compose screen and the emote grid only where no text is. The
// rectangles of the text come from ChatLayout.h and EmoteGrid.h; the screen's own text is
// checked on pixels by chat-render.
//
//   make chat-test

#include "ChatLogo.h"

#include <cstdio>
#include <cstdlib>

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

static bool inside(const ChatRect& r, const ChatRect& outer)
{
    return r.x >= outer.x && r.y >= outer.y && r.x + r.width <= outer.x + outer.width && r.y + r.height <= outer.y + outer.height;
}

// The art's shape kept to within a pixel of rounding.
static bool sameShape(const ChatRect& r, int artWidth, int artHeight)
{
    return std::abs(r.width * artHeight - r.height * artWidth) <= std::max(artWidth, artHeight);
}

static void fitting()
{
    ChatRect slot = ChatLogo::inSlot(81, 92);
    check(slot.width == 81 && slot.height == 92, "the 81x92 art draws 1:1 in the slot");
    check(slot.y - kPreview.y == ChatLogo::kPad && kPreview.y + kPreview.height - slot.y - slot.height == ChatLogo::kPad, "8 px over and under it");
    check(std::abs((slot.x - kPreview.x) - (kPreview.x + kPreview.width - slot.x - slot.width)) <= 1, "centered across the slot");
    check(inside(slot, kPreview), "inside the slot");

    ChatRect tile = ChatLogo::inSlot(92, 92);
    check(tile.width == 92 && tile.height == 92 && tile.y - kPreview.y == 8, "the 92x92 tile draws 1:1, 8 px over and under");

    ChatRect roomy = ChatLogo::fit({ 0, 0, 400, 400 }, 8, 81, 92);
    check(roomy.width == 81 && roomy.height == 92, "it never grows past its own size");
    check(roomy.x == 159 && roomy.y == 154, "centered in a roomy area");

    ChatRect wide = ChatLogo::fit({ 100, 50, 300, 60 }, 4, 81, 92);
    check(wide.height == 52 && sameShape(wide, 81, 92), "a short area sets the scale by height");
    ChatRect narrow = ChatLogo::fit({ 10, 10, 50, 200 }, 8, 81, 92);
    check(narrow.width == 34 && sameShape(narrow, 81, 92), "a narrow area sets the scale by width");

    check(ChatLogo::empty(ChatLogo::fit({ 0, 0, 16, 100 }, 8, 81, 92)), "no room at all gives nothing");
    check(ChatLogo::empty(ChatLogo::fit({ 0, 0, 100, 100 }, 8, 0, 92)), "no art gives nothing");

    bool all = true;
    for (int w = 17; w < 260; w += 13) {
        for (int h = 17; h < 130; h += 7) {
            for (int pad : { 4, 8 }) {
                ChatRect area { 3, 5, w, h };
                ChatRect r = ChatLogo::fit(area, pad, 81, 92);
                if (ChatLogo::empty(r))
                    continue;
                ChatRect room { area.x + pad, area.y + pad, w - 2 * pad, h - 2 * pad };
                all &= inside(r, room) && sameShape(r, 81, 92) && r.width <= 81 && r.height <= 92
                    && std::abs((r.x - area.x) - (area.x + w - r.x - r.width)) <= 1 && std::abs((r.y - area.y) - (area.y + h - r.y - r.height)) <= 1;
            }
        }
    }
    check(all, "every area: inside its padding, same shape, no growth, centered");
    check(ChatLogo::padFor({ 0, 0, 100, 42 }) == 4 && ChatLogo::padFor(kPreview) == 8, "4 px in the cells under 60 px tall, 8 px in the slot");
}

static void compose()
{
    int shown = 0;
    bool placed = true;
    bool clear = true;
    bool belowKeys = true;
    for (int label = 40; label <= 420; label += 20) {
        for (int lines = 0; lines <= kWidth; lines += 7) {
            ChatRect r = ChatLogo::inCompose(lines, label, 81, 92);
            if (ChatLogo::empty(r))
                continue;
            ++shown;
            ChatRect bar { 34, 0, label - 34, kBarHeight };
            ChatRect text { kChatLeft, kComposeLinesTop, lines - kChatLeft, kComposeBox.y - 2 - kComposeLinesTop };
            placed &= r.x >= 0 && r.y >= 0 && r.x + r.width <= kWidth - kPreviewRight && r.y + r.height <= kComposeBox.y - 2;
            clear &= !overlaps(r, bar) && !overlaps(r, text) && !overlaps(r, kComposeBox) && !overlaps(r, kEmotes);
            belowKeys &= r.y + r.height <= kKeysTop;
        }
    }
    check(shown > 0, "some compose layouts take the logo");
    check(placed, "always on screen, right of the chat's left, above the compose box");
    check(clear, "never over the label, the visible chat text, the compose box or the emote button");
    check(belowKeys, "never under the keys");

    ChatRect shortLines = ChatLogo::inCompose(330, 180, 81, 92);
    check(shortLines.height == 74 && shortLines.y >= kComposeLinesTop + 8, "short lines: the strip on their right, 74 px high with 8 px around");
    check(shortLines.x > 330 + ChatLogo::kGap, "and clear of the text");
    ChatRect fullLines = ChatLogo::inCompose(842, 180, 81, 92);
    check(fullLines.y == 4 && fullLines.height == 20, "full-width lines: the bar's right end, 20 px high");
    check(fullLines.x >= 180 + 12, "clear of the label");
    check(ChatLogo::empty(ChatLogo::inCompose(842, 800, 81, 92)), "full lines and a label that long: no room, no logo");
    ChatRect empty = ChatLogo::inCompose(200, 180, 81, 92);
    check(empty.height == 74, "the welcome line leaves the strip");
    check(ChatLogo::composeStrip(0).width == kPreview.width, "the strip is as wide as the slot at most");
    check(ChatLogo::composeStrip(0).x == kPreview.x, "and on the slot's columns");
}

static void grid()
{
    using namespace EmoteLayout;
    ChatRect gap = ChatLogo::gridGap(0);
    bool clear = true;
    for (int t = 0; t < 3; ++t)
        clear &= !overlaps(gap, kTabs[t]);
    check(clear && !overlaps(gap, kAbc) && !overlaps(gap, kGrid), "the gap is clear of the tabs, ABC and the grid");
    ChatRect r = ChatLogo::fit(gap, ChatLogo::padFor(gap), 81, 92);
    check(!ChatLogo::empty(r) && r.height == 34 && inside(r, gap), "34 px high in the tab bar's gap, 4 px around");
    bool noteClear = true;
    for (int noteRight = 420; noteRight < 740; noteRight += 10) {
        ChatRect g = ChatLogo::gridGap(noteRight);
        ChatRect l = ChatLogo::fit(g, ChatLogo::padFor(g), 81, 92);
        if (!ChatLogo::empty(l))
            noteClear &= l.x >= noteRight + 12 + 4 && !overlaps(l, kAbc) && l.y + l.height < kTabHeight;
    }
    check(noteClear, "with the note up, right of its text and left of ABC");
    check(ChatLogo::empty(ChatLogo::fit(ChatLogo::gridGap(720), 4, 81, 92)), "a note that fills the bar leaves no logo");
}

int main()
{
    fitting();
    compose();
    grid();
    printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
