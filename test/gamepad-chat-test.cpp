// GamePadChat's states the way EngineThread.cpp drives them, its JSON and ChatLog's ring.
//
//   make chat-test

#include "AtomicFile.h"
#include "ChatPip.h"
#include "EngineSupport.h"
#include "GamePadChat.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace TwitchTV;
using Mode = GamePadChat::Mode;
using Do = GamePadChat::Do;
using Focus = GamePadChat::Focus;

// No pictures here: every emote lays out as its chip.
cairo_surface_t* TwitchTV::EmoteImages::get(const std::string&) { return nullptr; }

static int failures = 0;

static std::string readAll(const std::string& path)
{
    std::string text;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        char buffer[256];
        size_t got;
        while ((got = fread(buffer, 1, sizeof(buffer), f)) > 0)
            text.append(buffer, got);
        fclose(f);
    }
    return text;
}

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++failures;
}

static const char* const kInfo = R"({"channel":"LanternLight","login":"lanternlight","game":"Hollow Lantern","tags":["English","Speedrun"],"viewers":42597,"live":true})";

// A touch down and up at x, y: what either one did.
static Do tapUp(GamePadChat& chat, int x, int y, bool focused)
{
    Do down = chat.tap(x, y, focused);
    Do up = chat.lift();
    return down != Do::Nothing ? down : up;
}

static void tapAt(GamePadChat& chat, const ChatRect& rect, bool focused, Do& out)
{
    out = tapUp(chat, rect.x + rect.width / 2, rect.y + rect.height / 2, focused);
}

static ChatLine named(const std::string& name)
{
    ChatLine line;
    line.name = name;
    line.text = "t";
    return line;
}

static bool same(const ChatRect& a, const ChatRect& b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

// The video slot across compose, fed the way EngineThread.cpp's chatPaint() feeds it: the stream's
// video stays from the keys coming up to Send, the back arrow key and HOME taking them down.
static void composeKeepsVideo()
{
    using namespace ChatLayout;
    GamePadChat chat(true);
    ChatPip pip(true);
    uint32_t pictures = 0;
    double now = 0;
    auto step = [&] {
        ChatPip::Inputs in;
        in.chatView = chat.videoSlot();
        in.live = chat.info().live;
        in.tvPictures = ++pictures;
        now += 33;
        return pip.update(in, now);
    };
    chat.start(true);
    chat.update(kInfo);
    step();
    check(pip.shown() && same(chat.videoRect(), kPreview), "compose: the video shows in the chat view's slot");
    uint32_t changes = pip.changes();
    check(chat.pressA(true) == Do::ShowKeyboard && chat.mode() == Mode::Compose, "compose: A opens the keys");
    step();
    check(pip.shown() && chat.videoSlot() && same(chat.videoRect(), kPreview), "compose: with the keys up the video stays in the same slot");
    check(kPreview.y + kPreview.height <= kComposeBox.y && kPreview.y + kPreview.height <= kKeysTop, "compose: the slot is clear of the compose box and the keys");
    chat.pressMinus();
    step();
    check(pip.shown() && same(chat.videoRect(), EmoteLayout::kVideo), "compose: the emote grid moves it to the tab bar's cell");
    check(EmoteLayout::kVideo.x >= EmoteLayout::kTabs[2].x + EmoteLayout::kTabs[2].width + 6 && EmoteLayout::kVideo.x + EmoteLayout::kVideo.width + 6 == EmoteLayout::kAbc.x
            && EmoteLayout::kVideo.y + EmoteLayout::kVideo.height <= EmoteLayout::kGrid.y,
        "compose: the grid's cell sits between the tabs and ABC, over the tiles");
    check(std::fabs(EmoteLayout::kVideo.width * 9.0 / 16 / EmoteLayout::kVideo.height - 1) <= 0.05, "compose: the grid's cell is within 5 percent of 16:9, so a 16:9 picture fills it");
    chat.pressMinus();
    step();
    check(same(chat.videoRect(), kPreview), "compose: back to the text, back to the slot");
    chat.typed("hello");
    chat.closed(true);
    step();
    check(chat.mode() == Mode::Chat && pip.shown() && same(chat.videoRect(), kPreview), "compose: after Send the chat view and the video in its slot");
    chat.pressA(true);
    step();
    chat.typed("kept");
    chat.closed(false);
    step();
    check(chat.mode() == Mode::Chat && pip.shown() && chat.draft() == "kept", "compose: after the back arrow key the same");
    chat.pressA(true);
    chat.pressMinus();
    step();
    chat.closed(false);
    step();
    check(chat.mode() == Mode::Chat && pip.shown() && same(chat.videoRect(), kPreview), "compose: closed from the grid, the slot again");
    check(pip.changes() == changes, "compose: the video never went off through all of it");
    chat.pressA(true);
    check(chat.released() == Do::HideKeyboard && chat.videoSlot(), "compose: HOME takes the keys down and keeps the slot");
    chat.leave();
    step();
    check(!pip.shown() && !strcmp(pip.why(), "the chat screen isn't up"), "compose: the mirror takes it off");
}

// A tap on the channel's picture asks the page to open the channel, the click the TV's pointer and A
// make on the same picture (starshot's check_chat_gamepad.js clicks both and compares the link).
static void avatarTap()
{
    using namespace ChatLayout;
    GamePadChat chat(true);
    chat.start(true);
    chat.update(kInfo);
    Do did = Do::Nothing;
    tapAt(chat, kAvatar, false, did);
    check(did == Do::OpenChannel && chat.mode() == Mode::Chat, "a tap on the picture asks the page to open the channel and stays in the chat view");
    did = tapUp(chat, kAvatarTouch.x, kAvatarTouch.y, false);
    check(did == Do::OpenChannel, "the touch area's corner counts");
    did = tapUp(chat, kAvatarTouch.x + kAvatarTouch.width - 1, kAvatarTouch.y + kAvatarTouch.height - 1, false);
    check(did == Do::OpenChannel, "the touch area's far corner counts");
    did = tapUp(chat, kAvatarTouch.x - 1, kAvatar.y + 32, false);
    check(did == Do::Nothing, "a tap just outside the area does nothing");
    did = chat.tap(kInfoLeft + 4, kAvatar.y + 32, false);
    check(did == Do::Nothing, "a tap on the text does nothing");
    tapAt(chat, kBack, false, did);
    check(did == Do::Nothing && chat.mirror(), "back still leaves, and not by way of the picture");
    chat.start(true);
    chat.pressA(true);
    check(chat.mode() == Mode::Compose, "compose up");
    tapAt(chat, kAvatar, true, did);
    check(did == Do::Nothing, "the picture does nothing while composing");
}

// Measured header widths choose the icon's line without a font or cairo.
static void shareHeader()
{
    using namespace ChatLayout;
    using Target = ChatPressed::Target;
    auto near = [](double a, double b) { return std::fabs(a - b) < 0.001; };
    auto overlaps = [](const ChatRect& a, const ChatRect& b) {
        return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
    };
    auto shortName = header(120, 119, 90, 55, 100, 12, 15, 11);
    check(shortName.shareOnName && near(shortName.shareX, kInfoLeft + 119 + 12)
            && near(shortName.shareHeight, 20) && near(shortName.shareWidth, 20 * 19 / 17.8),
        "share: a short name keeps a 20 px icon 12 px after its last letter, with no pipe");
    check(near(shortName.shareY + shortName.shareHeight / 2, kNameBaseline - 15 / 2.0),
        "share: the name icon centers between the measured ascenders and baseline");
    double limit = kInfoRight - kInfoLeft - 12 - shortName.shareWidth;
    check(header(limit, limit, 90, 55, 100, 12, 15, 11).shareOnName
            && !header(limit + 0.01, limit + 0.01, 90, 55, 100, 12, 15, 11).shareOnName,
        "share: an exact fit stays on the name, any ellipsis with the reservation uses the subline");
    std::string widest(25, 'W');
    double wide = widest.size() * (472.0 / 25);
    auto fallback = header(wide, wide, 90, 55, 100, 12, 15, 11);
    check(!fallback.shareOnName && near(fallback.shareHeight, 16)
            && near(fallback.shareX, kInfoLeft + 90 + 55 + 100 + 3 * 12),
        "share: 25 widest letters put the icon after game, time and viewers, with pipes");
    check(near(fallback.shareY + fallback.shareHeight / 2, kSubBaseline - 11 / 2.0),
        "share: the subline icon centers on its own ascenders and baseline");
    auto crowded = header(wide, wide, 900, 55, 100, 12, 15, 11);
    check(crowded.gameWidth < 900 && near(crowded.shareX + crowded.shareWidth, kInfoRight)
            && near(crowded.gameWidth + 55 + 100 + 3 * 12 + crowded.shareWidth, kInfoRight - kInfoLeft),
        "share: a long game gives up room for the full time, viewers, pipes and icon");
    check(wide <= kInfoRight - kInfoLeft, "share: the fallback leaves the name its full width");
    for (double time : { 0.0, 55.0 }) {
        for (double viewers : { 0.0, 100.0 }) {
            for (double game : { 0.0, 90.0, 900.0 }) {
                auto h = header(wide, wide, game, time, viewers, 12, 15, 11);
                int parts = (game > 0) + (time > 0) + (viewers > 0);
                check(!h.shareOnName && near(h.shareX, kInfoLeft + h.gameWidth + time + viewers + parts * 12)
                        && h.shareX >= kInfoLeft && h.shareX + h.shareWidth <= kInfoRight + 0.001,
                    "share: missing game, time or viewers leaves only the separators between parts");
            }
        }
    }
    check(shortName.shareTouch.width >= 44 && shortName.shareTouch.height >= 44,
        "share: an unconstrained name icon has a 44 by 44 touch box");
    check(fallback.shareTouch.width >= 44 && fallback.shareTouch.height >= 44,
        "share: an unconstrained subline icon has a 44 by 44 touch box");
    auto leftEdge = header(wide, wide, 0, 0, 0, 12, 15, 11);
    check(leftEdge.shareTouch.x == kAvatarTouch.x + kAvatarTouch.width && leftEdge.shareTouch.width < 44
            && crowded.shareTouch.x + crowded.shareTouch.width == kBack.x && crowded.shareTouch.width < 44,
        "share: only the padding shrinks beside Avatar or Back");
    for (auto h : { shortName, fallback, crowded, leftEdge }) {
        auto box = h.shareTouch;
        bool clamped = box.x == kAvatarTouch.x + kAvatarTouch.width || box.x + box.width == kBack.x;
        check((clamped || box.width >= 44) && box.height >= 44
                && !overlaps(box, kAvatarTouch) && !overlaps(box, kBack)
                && box.y >= 0 && box.y + box.height <= kTopHeight,
            "share: the touch box is at least 44 px except padding clamped at another target");
        check(box.contains(static_cast<int>(h.shareX + h.shareWidth / 2), static_cast<int>(h.shareY + h.shareHeight / 2)),
            "share: the touch box contains the drawn icon's center");
        GamePadChat chat(true, true);
        chat.start(true);
        chat.update(kInfo);
        chat.setHeader(h);
        chat.frame(1000);
        chat.tap(box.x, box.y, false);
        check(chat.press().target() == Target::Share && chat.press().held(), "share: hit testing returns Share at the touch box's corner");
        chat.frame(1060);
        check(near(chat.pressAmount(Target::Share), 1), "share: the icon gets the full press-in feedback in 60 ms");
        chat.drag(box.x, box.y - 1);
        check(!chat.press().held() && chat.lift() == Do::Nothing && chat.mode() == Mode::Chat,
            "share: leaving the touch box cancels the press and the action");
        for (auto point : { std::pair<int, int> { box.x - 1, box.y }, { box.x + box.width, box.y },
                 { box.x, box.y - 1 }, { box.x, box.y + box.height } }) {
            chat.tap(point.first, point.second, false);
            check(chat.press().target() != Target::Share || !chat.press().held(), "share: just outside the box does not hit Share");
            chat.lift();
            chat.start(true);
        }
        chat.tap(box.x + box.width - 1, box.y + box.height - 1, false);
        check(chat.press().target() == Target::Share && chat.lift() == Do::Share && chat.mode() == Mode::Chat,
            "share: the far corner asks for the player's button on lift and waits in chat");
        check(!chat.shareClicked(false) && chat.mode() == Mode::Chat, "share: a missing page button leaves chat up");
        check(chat.shareClicked(true) && chat.mirror(), "share: a clicked page button mirrors its dialog");
        chat.start(true);
        chat.pressA(true);
        check(tapUp(chat, box.x, box.y, true) == Do::Nothing, "share: the header target is inactive in compose");
    }
}

// The bridge switch gates the icon and stale touch geometry; a missing button keeps the draft.
static void shareAvailability()
{
    using namespace ChatLayout;
    using Target = ChatPressed::Target;
    const char* prior = std::getenv("HOMEBREW_COMMUNITY");
    bool hadPrior = prior;
    std::string saved = prior ? prior : "";
    setenv("HOMEBREW_COMMUNITY", "0", 1);
    GamePadChat off(true, Present::flag("HOMEBREW_COMMUNITY", true));
    if (hadPrior)
        setenv("HOMEBREW_COMMUNITY", saved.c_str(), 1);
    else
        unsetenv("HOMEBREW_COMMUNITY");
    off.start(true);
    off.update(kInfo);
    auto shown = header(120, 119, 900, 55, 100, 12, 15, 11);
    auto hidden = header(120, 119, 900, 55, 100, 12, 15, 11, off.shareOn());
    check(!off.shareOn() && hidden.shareWidth == 0 && hidden.shareHeight == 0
            && hidden.shareTouch.width == 0 && hidden.shareTouch.height == 0,
        "share: HOMEBREW_COMMUNITY=0 leaves no icon or touch box");
    auto wideHidden = header(472, 472, 900, 55, 100, 12, 15, 11, false);
    check(wideHidden.gameWidth == kInfoRight - kInfoLeft - 55 - 100 - 2 * 12,
        "share: HOMEBREW_COMMUNITY=0 reserves no icon or extra pipe on the subline");
    off.setHeader(shown);
    int x = shown.shareTouch.x + shown.shareTouch.width / 2;
    int y = shown.shareTouch.y + shown.shareTouch.height / 2;
    off.tap(x, y, false);
    check(off.press().target() != Target::Share && off.lift() == Do::Nothing && off.mode() == Mode::Chat,
        "share: HOMEBREW_COMMUNITY=0 rejects Share even with stale touch geometry");
    check(!off.shareClicked(true) && off.mode() == Mode::Chat, "share: a disabled bridge ignores a click reply");

    GamePadChat chat(true, true);
    chat.start(true);
    chat.update(kInfo);
    chat.pressA(true);
    chat.typed("A draft");
    chat.closed(false);
    chat.setHeader(shown);
    check(tapUp(chat, x, y, true) == Do::Share && chat.mode() == Mode::Chat,
        "share: tapping waits for the page button before leaving chat");
    check(!chat.shareClicked(false) && chat.mode() == Mode::Chat && chat.draft() == "A draft" && chat.info().channel == "LanternLight",
        "share: a missing button keeps the chat view, draft and channel");
    check(tapUp(chat, x, y, true) == Do::Share && chat.shareClicked(true) && chat.mirror() && chat.draft() == "A draft",
        "share: a later tap can open the button and keep the draft");
}

// A refusal from the page after Send: the keys closed and the draft went, and the text shows wrapped
// above the Send bar until it's tapped, typed over, a message goes or the chat screen does.
static void refusalNotice()
{
    using namespace ChatLayout;
    ChatMeasure measure = [](const char*, size_t length, ChatFont) { return static_cast<double>(length) * 8; };
    GamePadChat chat(true);
    chat.start(true);
    chat.update(kInfo);
    chat.frame(1000);
    chat.pressA(true);
    chat.typed("hello");
    chat.closed(true);
    chat.setNotice("This room is in slow mode.", measure);
    chat.sendAnswered("This room is in slow mode.");
    check(chat.mode() == Mode::Chat && chat.draft() == "hello" && chat.notice() == "This room is in slow mode.", "notice: after Send the chat view shows why the message was refused and keeps the draft");
    check(chat.noticeRows().size() == 1 && chat.noticeRect().y + chat.noticeRect().height < kSendBar.y, "notice: one row, above the Send bar");
    uint32_t changes = chat.changes();
    chat.frame(1000 + 60000);
    check(chat.notice() == "This room is in slow mode." && chat.changes() == changes, "notice: a minute on it's still there");
    std::string help = "Your account must have a verified phone number to chat in this channel. Verify it in Settings, Security and Privacy, at twitch.tv/settings/security on a computer or phone.";
    chat.setNotice(help, measure);
    check(chat.noticeRows().size() == 2, "notice: a long one wraps to two rows");
    std::string joined = chat.noticeRows()[0] + chat.noticeRows()[1];
    check(joined == help && chat.noticeRows()[0].back() == ' ', "notice: every word shows, broken after a space");
    for (const auto& row : chat.noticeRows())
        check(row.size() * 8 <= GamePadChat::kNoticeWidth + 8, "notice: each row fits its width");
    chat.setNotice(std::string(500, 'x'), [](const char*, size_t length, ChatFont) { return static_cast<double>(length) * 10; });
    check(chat.notice().size() == GamePadChat::kNoticeMost && chat.noticeRows().size() == GamePadChat::kNoticeRows
            && chat.noticeRows().back().substr(chat.noticeRows().back().size() - 3) == "...",
        "notice: it is cut to kNoticeMost and kNoticeRows, the last row ending in ...");
    chat.setNotice(std::string((GamePadChat::kNoticeMost - 1), 'a') + "\xc3\xa9", measure);
    check(chat.notice().size() == (GamePadChat::kNoticeMost - 1), "notice: the cut doesn't split a character");
    ChatRect box = chat.noticeRect();
    check(tapUp(chat, box.x + 20, box.y + box.height / 2, false) == Do::Nothing && chat.notice().empty() && chat.mode() == Mode::Chat,
        "notice: a tap on it takes it away and stays in the chat view");
    chat.setNotice("Your message failed to send.", measure);
    chat.setNotice("", measure);
    check(chat.notice().empty() && chat.noticeRows().empty(), "notice: an empty text takes it away");
    chat.setNotice("Your message failed to send.", measure);
    chat.pressA(true);
    chat.typed("again");
    check(chat.notice().empty(), "notice: typing again takes it away");
    chat.closed(false);
    chat.setNotice("a", measure);
    chat.gamePadGone();
    check(chat.notice().empty(), "notice: leaving the chat screen takes it away");
}

// The uptime on the info card moves every second, so a quiet chat draws again at each new one.
static void uptimeRuns()
{
    using std::chrono::milliseconds;
    GamePadChat chat(true);
    chat.start(true);
    chat.update(R"({"channel":"c","uptime":100,"live":true})");
    auto t0 = chat.info().received;
    chat.frame(0, t0);
    uint32_t drawn = chat.changes();
    check(chat.clockTicks() == 1, "uptime: the first second shown counts");
    chat.frame(100, t0 + milliseconds(400));
    check(chat.changes() == drawn && chat.clockTicks() == 1, "uptime: the same second asks for no draw");
    chat.frame(1100, t0 + milliseconds(1000));
    check(chat.changes() != drawn && chat.clockTicks() == 2, "uptime: a new second asks for a draw");
    drawn = chat.changes();
    chat.frame(1200, t0 + milliseconds(1900));
    check(chat.changes() == drawn, "uptime: and again only at the next one");
    chat.frame(2200, t0 + milliseconds(2000));
    check(chat.clockTicks() == 3, "uptime: it keeps counting with no message");
    chat.setClock(false);
    drawn = chat.changes();
    chat.frame(5200, t0 + milliseconds(5000));
    check(chat.changes() == drawn && chat.clockTicks() == 3, "uptime: the switch off leaves it to other changes");
    chat.setClock(true);
    chat.update(R"({"channel":"c","uptime":-1,"live":true})");
    drawn = chat.changes();
    chat.frame(6200, chat.info().received + milliseconds(9000));
    check(chat.changes() == drawn, "uptime: an unknown uptime draws nothing");
}

// The pressed look on the touch controls: 60 ms in, 120 ms back, one control at a time, gone when the finger leaves,
// lifts or starts a scroll.
static void pressedLook()
{
    using namespace ChatLayout;
    using Target = ChatPressed::Target;
    auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    {
        ChatPressed p;
        ChatRect area { 0, 0, 10, 10 };
        check(near(p.amount(Target::Back, 0, 0), 0) && !p.animating(0), "pressed: nothing at rest");
        p.down(Target::Back, 0, area, 100);
        check(near(p.amount(Target::Back, 0, 100), 0) && p.animating(100), "pressed: a touch starts at 0 and animates");
        check(near(p.amount(Target::Back, 0, 130), 0.5) && near(p.amount(Target::Back, 0, 160), 1), "pressed: full in 60 ms");
        check(near(p.amount(Target::Tab, 0, 160), 0) && near(p.amount(Target::Back, 1, 160), 0), "pressed: only the pressed control and index");
        check(!p.animating(500) && near(p.amount(Target::Back, 0, 500), 1), "pressed: held still is not animating");
        p.up(500);
        check(near(p.amount(Target::Back, 0, 560), 0.5) && near(p.amount(Target::Back, 0, 620), 0) && !p.animating(620), "pressed: back to 0 in 120 ms");
        p.down(Target::Tile, 3, area, 1000);
        p.up(1030);
        check(near(p.amount(Target::Tile, 3, 1030), 0.5) && near(p.amount(Target::Tile, 3, 1090), 0), "pressed: a short touch returns from where it got to");
        check(near(ChatPressed::scaleFor(1), 0.97) && near(ChatPressed::scaleFor(0), 1), "pressed: 0.97 at full");
        check(ChatPressed::shade(0xffffff, 0) == 0xffffff && ChatPressed::shade(0xffffff, 1) == 0xb3b3b3 && ChatPressed::shade(0x6441a5, 1) < 0x6441a5,
            "pressed: the color darkens by kDim at full");
    }
    {
        GamePadChat chat(true);
        chat.start(true);
        chat.update(kInfo);
        chat.frame(1000);
        uint32_t before = chat.changes();
        chat.tap(kAvatar.x + kAvatar.width / 2, kAvatar.y + kAvatar.height / 2, false);
        check(chat.press().held() && chat.press().target() == Target::Avatar && chat.changes() != before, "pressed: a touch on the picture presses it and asks for a draw");
        chat.frame(1030);
        check(near(chat.pressAmount(Target::Avatar), 0.5) && chat.pressAnimating(), "pressed: half way after 30 ms");
        chat.frame(1100);
        check(near(chat.pressAmount(Target::Avatar), 1) && !chat.pressAnimating(), "pressed: held after 60 ms");
        chat.lift();
        check(!chat.press().held(), "pressed: lifting lets go");
        chat.frame(1160);
        check(near(chat.pressAmount(Target::Avatar), 0.5) && chat.pressAnimating(), "pressed: back half way after 60 ms");
        chat.frame(1300);
        check(near(chat.pressAmount(Target::Avatar), 0) && !chat.pressAnimating(), "pressed: back after 120 ms");
        chat.tap(kInfoLeft + 4, kAvatar.y + 32, false);
        check(!chat.press().held(), "pressed: a touch on bare text presses nothing");
        chat.lift();
        chat.tap(kSendBar.x + 5, kSendBar.y + 5, false);
        chat.lift();
        chat.frame(1500);
        check(chat.pressAmount(Target::SendBar) == 0 && chat.mode() == Mode::Compose, "pressed: the send bar's look is over when its screen is");
    }
    {
        GamePadChat chat(true);
        std::string list = R"({"list":"global","emotes":[)";
        for (int i = 0; i < 100; ++i)
            list += std::string(i ? "," : "") + R"({"id":")" + std::to_string(i) + R"(","name":"e)" + std::to_string(i) + R"("})";
        list += "]}";
        chat.emotes(list);
        chat.start(true);
        chat.pressA(true);
        chat.pressMinus();
        chat.frame(0);
        // The global tab first, so there are tiles.
        chat.tap(EmoteLayout::kTabs[2].x + 4, EmoteLayout::kTabs[2].y + 4, false);
        check(chat.press().target() == Target::Tab && chat.press().index() == 2, "pressed: a touch on a grid tab presses it");
        chat.lift();
        int inset = (EmoteLayout::kPitch - EmoteLayout::kTile) / 2;
        int tx = EmoteLayout::kGrid.x + inset + 10, ty = EmoteLayout::kGrid.y + inset + 10;
        chat.frame(200);
        chat.tap(tx, ty, false);
        check(chat.press().held() && chat.press().target() == Target::Tile && chat.press().index() == 0, "pressed: a touch on a tile presses that tile");
        chat.drag(tx + 2, ty + 2);
        check(chat.press().held(), "pressed: a small move on the tile keeps it");
        chat.drag(tx + EmoteLayout::kPitch, ty);
        check(!chat.press().held(), "pressed: a finger that leaves the tile lets go");
        chat.lift();
        chat.frame(400);
        chat.tap(tx, ty, false);
        chat.drag(tx, ty - 60);
        check(!chat.press().held(), "pressed: a drag that turns into a scroll lets go");
        chat.lift();
        chat.frame(600);
        chat.tap(EmoteLayout::kGrid.x + 1, EmoteLayout::kGrid.y + 1, false);
        check(!chat.press().held(), "pressed: the gap between tiles presses nothing");
        chat.lift();
    }
}

// Back, the video, the picture and the Send bar act when the finger lifts on them, and a finger
// that slides off first does nothing.
static void liftCommits()
{
    using namespace ChatLayout;
    GamePadChat chat(true);
    chat.start(true);
    chat.update(kInfo);
    check(chat.tap(kBack.x + 2, kBack.y + 2, true) == Do::Nothing && chat.mode() == Mode::Chat, "lift: back does nothing on the touch down");
    check(chat.lift() == Do::Nothing && chat.mirror(), "lift: and leaves on the lift");
    chat.start(true);
    chat.tap(kBack.x + 2, kBack.y + 2, true);
    chat.drag(400, 300);
    chat.lift();
    check(chat.mode() == Mode::Chat, "lift: sliding off back stays in the chat view");
    chat.tap(kPreview.x + 4, kPreview.y + 4, true);
    chat.drag(kPreview.x + 8, kPreview.y + 6);
    chat.lift();
    check(chat.mirror(), "lift: a small move on the video still leaves");
    chat.start(true);
    check(chat.tap(kAvatarTouch.x, kAvatarTouch.y, false) == Do::Nothing, "lift: the picture does nothing on the touch down");
    check(chat.lift() == Do::OpenChannel, "lift: and opens the channel on the lift");
    chat.tap(kAvatarTouch.x, kAvatarTouch.y, false);
    chat.drag(kInfoLeft + 40, kAvatar.y + 32);
    check(chat.lift() == Do::Nothing, "lift: sliding off the picture opens nothing");
    check(chat.tap(kSendBar.x + 5, kSendBar.y + 5, true) == Do::Nothing && chat.mode() == Mode::Chat, "lift: the Send bar does nothing on the touch down");
    check(chat.lift() == Do::ShowKeyboard && chat.mode() == Mode::Compose, "lift: and opens the keys on the lift");
}

// A refusal belongs to the channel it came from, and the connection's notices follow the
// connection: typing keeps the lost one, and the connected one goes by itself.
static void noticeLifetimes()
{
    ChatMeasure measure = [](const char*, size_t length, ChatFont) { return static_cast<double>(length) * 8; };
    GamePadChat chat(true);
    chat.start(true);
    chat.update(kInfo);
    chat.frame(1000);
    chat.setNotice("You are timed out for 10 more minutes.", measure);
    chat.update(R"({"channel":"Other","login":"other","live":true})");
    check(chat.notice().empty(), "notice: another channel's chat screen doesn't show the last channel's refusal");
    chat.setNotice(GamePadChat::kLostNotice, measure);
    chat.pressA(true);
    chat.typed("h");
    check(chat.notice() == GamePadChat::kLostNotice, "notice: typing keeps the connection lost notice while the chat is down");
    chat.closed(false);
    chat.frame(2000);
    chat.setNotice(GamePadChat::kConnectedNotice, measure);
    chat.frame(2000 + GamePadChat::kConnectedNoticeMs - 100);
    check(chat.notice() == GamePadChat::kConnectedNotice, "notice: the connected notice shows for a while");
    uint32_t changes = chat.changes();
    chat.frame(2000 + GamePadChat::kConnectedNoticeMs + 100);
    check(chat.notice().empty() && chat.changes() != changes, "notice: the connected notice goes by itself and draws again");
    chat.setNotice("This room is in slow mode.", measure);
    chat.frame(2000 + 3 * GamePadChat::kConnectedNoticeMs);
    check(chat.notice() == "This room is in slow mode.", "notice: a refusal doesn't go by itself");
}

int main()
{
    uptimeRuns();
    pressedLook();
    using namespace ChatLayout;
    composeKeepsVideo();
    avatarTap();
    shareHeader();
    shareAvailability();
    liftCommits();
    refusalNotice();
    noticeLifetimes();
    {
        GamePadChat off(true);
        check(!off.setNotice("nothing draws it", [](const char*, size_t length, ChatFont) { return static_cast<double>(length) * 8; }) && off.notice().empty(), "notice: with the chat screen off it isn't kept");
    }
    // What keeps the loop awake for a draw.
    {
        GamePadChat chat(true);
        const char* line = R"([{"id":"1","login":"a","display":"A","text":"hi"}])";
        ChatMeasure measure = [](const char*, size_t length, ChatFont) { return length * 8.0; };
        check(!chat.drawOwed(false, chat.changes(), Mode::Off), "the mirror owes no draw");
        uint32_t drawn = chat.changes();
        chat.messages(line, measure);
        check(chat.changes() != drawn && !chat.drawOwed(false, drawn, Mode::Off), "a message that comes in under the mirror owes none either");
        chat.start(true);
        check(chat.drawOwed(false, chat.changes(), Mode::Off), "the chat screen coming up owes one");
        drawn = chat.changes();
        check(!chat.drawOwed(true, drawn, Mode::Chat), "once drawn it owes none");
        chat.messages(line, measure);
        check(chat.drawOwed(true, drawn, Mode::Chat), "a message on the chat screen owes one");
        chat.leave();
        check(chat.drawOwed(true, drawn, Mode::Chat), "leaving owes the mirror");
        check(!chat.drawOwed(false, drawn, Mode::Chat), "with the mirror back nothing is owed, whatever was drawn last");
    }
    {
        GamePadChat chat(true);
        check(chat.mirror() && chat.mode() == Mode::Off, "off and mirroring to start with");
        check(chat.fieldFocused(false) == Focus::Page, "with the chat screen off and no GamePad a field gets the page's keyboard at once");
        chat.blurred();
        check(!chat.start(false) && chat.mirror(), "start with no GamePad answers false and keeps the mirror");
        uint32_t before = chat.changes();
        check(chat.start(true) && chat.mode() == Mode::Chat && !chat.mirror(), "start with a GamePad puts the chat view up");
        check(chat.changes() != before, "entering asks for a draw");
        check(chat.start(true) && chat.mode() == Mode::Chat, "a second start keeps the chat view");
        check(chat.fieldFocused(true) == Focus::Hold, "the box taking focus in the chat view brings no keyboard");
        check(!chat.holdsIdle(), "the chat view leaves the screensaver alone");

        check(chat.update(kInfo) == Do::Nothing && chat.info().channel == "LanternLight" && chat.info().viewers == 42597 && chat.info().live
                && chat.info().tags.size() == 2,
            "update fills the top");
        {
            ChatInfo parsed;
            bool ok = ChatInfo::parse(R"({"channel":"Lantern","extra":{"a":[1,{"b":null}],"c":"x"},"list":[1,true,{"k":2}],"flag":false,"nothing":null,"live":true,"viewers":7,"tags":["a",3,"b"]})", parsed);
            check(ok && parsed.channel == "Lantern" && parsed.live && parsed.viewers == 7 && parsed.tags.size() == 2,
                "info: an object, an array, a bool and a null it doesn't know are skipped, the rest still lands");
        }
        {
            std::string path = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/atomic-file-test.txt";
            remove(path.c_str());
            check(writeFileAtomic(path, "old") && readAll(path) == "old", "atomic write: a first write lands");
            check(writeFileAtomic(path, "newer") && readAll(path) == "newer" && readAll(path + ".part").empty(), "atomic write: a second one replaces it and leaves no .part");
            std::string half = path + ".part";
            FILE* f = fopen(half.c_str(), "wb");
            fwrite("ne", 1, 2, f);
            fclose(f);
            check(readAll(path) == "newer", "atomic write: a .part left by an interrupted write leaves the file whole");
            check(writeFileAtomic(path, "x") && readAll(path) == "x", "atomic write: the next write is not confused by the stale .part");
            remove(path.c_str());
            remove(half.c_str());
        }

        Do did;
        tapAt(chat, kSendBar, true, did);
        check(did == Do::ShowKeyboard && chat.mode() == Mode::Compose, "a Send bar tap with the box focused opens the keys");
        check(chat.holdsIdle(), "composing holds the screensaver off");
        chat.typed("hello");
        check(chat.draft() == "hello", "typed text is the draft");
        tapAt(chat, kEmotes, true, did);
        check(did == Do::Nothing && chat.mode() == Mode::Compose, "the emotes button does nothing yet");
        tapAt(chat, kPreview, true, did);
        check(did == Do::Nothing && chat.mode() == Mode::Compose, "the video does nothing while composing");
        tapAt(chat, kBack, true, did);
        check(did == Do::Nothing && chat.mode() == Mode::Compose, "where the back button is does nothing while composing");
        chat.closed(true);
        check(chat.mode() == Mode::Chat && chat.draft() == "hello", "Send closes the keys, stays in the chat view, keeps the draft while it sends");
        chat.sendAnswered("Sending...");
        check(chat.draft() == "hello", "a notice that isn't the message going keeps the draft");
        chat.sendAnswered("");
        check(chat.draft().empty(), "the page saying the message went empties the draft");
        chat.pressA(true);
        chat.typed("first");
        chat.closed(true);
        chat.pressA(true);
        chat.typed("second");
        chat.closed(false);
        chat.sendAnswered("");
        check(chat.draft() == "second", "the first message going leaves a draft typed after it");
        chat.pressA(true);
        chat.typed("");
        chat.closed(false);

        tapAt(chat, kSendBar, false, did);
        check(did == Do::FocusPageBox && chat.mode() == Mode::Compose, "a Send bar tap with no focused box asks the page to focus it");
        check(chat.fieldFocused(true) == Focus::Compose, "the box's focus then gets the compose keys");
        check(chat.fieldFocused(true) == Focus::Hold, "a later focus while composing brings nothing more");
        chat.typed("draft kept");
        chat.closed(false);
        check(chat.mode() == Mode::Chat && chat.draft() == "draft kept", "the back arrow key closes the keys and keeps the draft");
        check(chat.pressA(true) == Do::ShowKeyboard && chat.mode() == Mode::Compose, "A in the chat view opens the keys too");

        check(chat.released() == Do::HideKeyboard && chat.mode() == Mode::Chat && chat.draft() == "draft kept",
            "HOME takes the keys down and keeps the draft");
        before = chat.changes();
        chat.acquired();
        check(chat.mode() == Mode::Chat && chat.changes() != before, "back from HOME the keys stay down and the screen draws again");
        check(chat.released() == Do::Nothing, "HOME in the chat view has nothing to take down");

        tapAt(chat, kPreview, true, did);
        check(did == Do::Nothing && chat.mirror(), "a tap on the video gives the mirror back");
        check(chat.draft() == "draft kept", "the draft outlives the tap on the video");
        check(chat.fieldFocused(true) == Focus::Wait && chat.settle() == Focus::Page, "after the tap on the video another field gets the page's keyboard after its turn");
        chat.start(true);
        tapAt(chat, kPreview, true, did);
        check(chat.mirror(), "a tap on the preview goes back to the stream too");
        chat.start(true);
        chat.typed("ignored");
        tapUp(chat, kBack.x + 2, kBack.y + 2, true);
        check(chat.mirror(), "a tap at the back button's corner goes back to the stream");
        chat.start(true);
        tapUp(chat, kBack.x - 3, kBack.y + kBack.height / 2, true);
        check(chat.mode() == Mode::Chat, "a tap in the gap between the video and the button stays");
        tapUp(chat, kBack.x + kBack.width + 1, kBack.y + kBack.height / 2, true);
        check(chat.mode() == Mode::Chat, "a tap right of the button stays");
    }
    {
        GamePadChat chat(true);
        chat.start(true);
        chat.update(kInfo);
        chat.pressA(true);
        check(chat.update("null") == Do::HideKeyboard && chat.mirror() && chat.info().channel.empty(),
            "the page leaving the channel takes the keys and the chat screen down");
        chat.start(true);
        check(chat.gamePadGone() == Do::Nothing && chat.mirror(), "the GamePad going away ends the chat screen");
    }
    {
        GamePadChat chat(true);
        chat.start(true);
        chat.frame(1000);
        check(chat.pressA(false) == Do::FocusPageBox, "compose with no box asks for focus");
        chat.frame(1000 + GamePadChat::kFocusWaitMs - 1);
        check(chat.mode() == Mode::Compose, "it waits for the focus");
        chat.frame(1000 + GamePadChat::kFocusWaitMs + 1);
        check(chat.mode() == Mode::Chat, "and goes back to the chat view when none comes");
        check(chat.fieldFocused(true) == Focus::Hold, "a late focus brings no keys");
    }
    // The draft stays with the channel: keys down, HOME, Back to stream and the GamePad going keep
    // it; the page leaving the channel, another channel and a page load take it, with draftClears()
    // telling the app to empty the page's box.
    {
        GamePadChat chat(true);
        chat.start(true);
        chat.update(kInfo);
        chat.pressA(true);
        chat.typed("kept");
        uint32_t clears = chat.draftClears();
        chat.closed(false);
        chat.released();
        chat.acquired();
        Do did;
        tapAt(chat, kPreview, true, did);
        chat.start(true);
        chat.gamePadGone();
        chat.start(true);
        chat.update(kInfo);
        check(chat.draft() == "kept" && chat.draftClears() == clears, "keys down, HOME, Back to stream, the GamePad and the same channel again keep the draft");
        check(chat.update("null") == Do::Nothing && chat.draft().empty() && chat.draftClears() == clears + 1 && chat.mirror(),
            "the page leaving the channel takes the draft and asks for the box emptied");

        chat.start(true);
        chat.update(kInfo);
        chat.pressA(true);
        chat.typed("old channel");
        clears = chat.draftClears();
        check(chat.update(R"({"channel":"Other","login":"other","live":true})") == Do::HideKeyboard && chat.mode() == Mode::Chat
                && chat.draft().empty() && chat.draftClears() == clears + 1,
            "another channel takes the keys down and the draft with them, and keeps the chat view");
        chat.typed("ignored");
        check(chat.draft().empty(), "typing after the keys went down for it changes nothing");
        chat.pressA(true);
        chat.typed("again");
        clears = chat.draftClears();
        check(chat.pageLoading() == Do::HideKeyboard && chat.mirror() && chat.draft().empty() && chat.draftClears() == clears + 1,
            "a page load takes the keys, the chat screen and the draft");
        clears = chat.draftClears();
        check(chat.pageLoading() == Do::Nothing && chat.draftClears() == clears + 1, "a load with the chat screen off still empties the box");
    }
    // The lines of a channel the page left don't show in the next one, and a load takes them too.
    {
        ChatMeasure measure = [](const char*, size_t length, ChatFont) { return static_cast<double>(length) * 7; };
        GamePadChat chat(true);
        chat.start(true);
        chat.update(kInfo);
        chat.messages(R"([{"id":"1","login":"x","text":"from the first"}])", measure);
        check(chat.log().size() == 1, "a message from the page is in the log");
        chat.update("null");
        check(chat.log().size() == 1, "the page leaving keeps the lines, for the same channel to come back");
        chat.update(kInfo);
        check(chat.log().size() == 1, "and the same channel after a leave keeps them");
        chat.update("null");
        chat.update(R"({"channel":"Other","login":"other","live":true})");
        check(chat.log().size() == 0, "another channel after a leave starts with no lines");
        chat.messages(R"([{"id":"2","login":"y","text":"from the second"}])", measure);
        chat.pageLoading();
        check(chat.log().size() == 0, "a page load takes the lines");
        chat.update(R"({"channel":"Other","login":"other","live":true})");
        chat.messages(R"([{"id":"3","login":"z","text":"after the load"}])", measure);
        chat.update(R"({"channel":"Other","login":"other","viewers":5,"live":true})");
        check(chat.log().size() == 1, "an update for the same channel keeps its lines");
    }
    // The right stick scrolls the grid only while the grid shows.
    {
        GamePadChat chat(true);
        std::string list = R"({"list":"global","emotes":[)";
        for (int i = 0; i < 1000; ++i)
            list += std::string(i ? "," : "") + R"({"id":")" + std::to_string(i) + R"(","name":"e)" + std::to_string(i) + R"("})";
        list += "]}";
        check(chat.emotes(list), "a global list for the stick");
        check(!chat.stick(-1, 0) && !chat.stick(-1, 100), "with the chat screen off the stick is the page's");
        chat.start(true);
        chat.pressA(true);
        check(!chat.stick(-1, 200), "composing with the text showing, the stick is the page's");
        chat.pressMinus();
        check(chat.grid(), "Minus shows the grid");
        uint32_t before = chat.changes();
        check(chat.stick(-1, 300) && chat.picker().offset() == 0, "the grid takes the stick, and the first call only starts the clock");
        check(chat.stick(-1, 300 + 1000.0 / 60) && std::abs(chat.picker().offset() - EmoteStick::kMaxPx) < 1e-6 && chat.changes() != before,
            "a frame later the rows moved a frame's worth and the screen draws again");
        before = chat.changes();
        check(chat.stick(0.1, 300 + 2000.0 / 60) && chat.changes() == before, "in the dead zone nothing moves and nothing draws");
        chat.stick(-1, 300 + 5000);
        check(std::abs(chat.picker().offset() - EmoteStick::kMaxPx * (1 + GamePadChat::kStickMostFrames)) < 1e-6, "a long stall scrolls kStickMostFrames frames at most");
        chat.pressMinus();
        check(!chat.stick(-1, 6000), "back on the text the stick is the page's again");
    }
    {
        GamePadChat chat(false);
        check(!chat.on() && !chat.start(true) && chat.mirror(), "TWITCH_GAMEPAD_CHAT=0: start answers false");
    }
    {
        ChatInfo info;
        check(ChatInfo::parse(R"( {"channel":"a\"b\\c\u00e9\ud840\udc00","login":"","game":"x\ny","tags":[],"viewers":-1,"live":false} )", info)
                && info.channel == "a\"b\\c\xc3\xa9\xf0\xa0\x80\x80" && info.game == "x\ny" && info.viewers == -1 && !info.live && info.tags.empty(),
            "escapes, a surrogate pair and -1 viewers");
        check(ChatInfo::parse(R"({"channel":"c","title":"Hello \"there\"","uptime":3725,"viewers":5,"live":true})", info)
                && info.title == "Hello \"there\"" && info.uptime == 3725 && info.elapsed(info.received + std::chrono::seconds(10)) == 3735,
            "title and uptime, the time counting on from when it arrived");
        check(ChatInfo::parse(R"({"channel":"c","live":true})", info) && info.uptime == -1 && info.elapsed(info.received) == -1 && info.title.empty(),
            "no uptime stays unknown");
        check(uptimeText(5) == "0:05" && uptimeText(65) == "1:05" && uptimeText(3725) == "1:02:05" && uptimeText(86400 + 3661) == "1:01:01:01" && uptimeText(600) == "10:00",
            "the time reads as the page's own: m:ss, h:mm:ss, d:hh:mm:ss");
        check(ChatInfo::parse(R"({"channel":"\ud800x"})", info) && info.channel == "\xef\xbf\xbdx", "a lone surrogate becomes U+FFFD");
        ChatInfo kept;
        kept.channel = "kept";
        check(!ChatInfo::parse("null", kept) && !ChatInfo::parse("{\"channel\":", kept) && !ChatInfo::parse("{\"channel\":\"x\"", kept)
                && !ChatInfo::parse("{\"tags\":[\"a\"", kept) && kept.channel == "kept",
            "null and broken JSON leave the info as it was");
        check(ChatInfo::parse(R"({"viewers":99999999999999999999})", info) && info.viewers > 0, "a huge count stays positive");
        check(ChatInfo::parse(R"({"channel":"c","avatar":"https://static-cdn.jtvnw.net/p-70x70.png"})", info)
                && info.avatar == "https://static-cdn.jtvnw.net/p-70x70.png" && ChatInfo::parse(kInfo, info) && info.avatar.empty(),
            "avatar reads, and none is empty");
    }
    {
        ChatLog log;
        uint32_t before = log.changes();
        for (int i = 0; i < 306; ++i)
            log.add(named("n" + std::to_string(i)));
        check(log.size() == ChatLog::kKeep && log.at(0).name == "n6" && log.at(log.size() - 1).name == "n305", "the ring keeps the newest 300, oldest first");
        check(log.changes() == before + 306, "every add is a change");
        GamePadChat chat(true);
        uint32_t chatBefore = chat.changes();
        chat.log().add(named("a"));
        check(chat.changes() != chatBefore, "a new line asks the chat screen for a draw");
    }
    {
        // The TV page's chat box: its focus asks for the chat screen in the same turn, before or
        // after the app hears of the focus, and the page's keyboard never comes for it.
        GamePadChat chat(true);
        check(chat.fieldFocused(true) == Focus::Wait, "a field focus with a GamePad waits for the turn");
        check(chat.start(true) && chat.mode() == Mode::Chat && chat.chatField(), "start() in that turn makes it the chat box");
        check(chat.settle() == Focus::Hold, "and settles with no page keyboard");
        check(chat.settle() == Focus::Hold, "a settle with nothing waiting does nothing");
        chat.leave();
        chat.blurred();

        check(chat.start(true) && chat.mode() == Mode::Chat, "start() first, the way WebKit orders the focus events");
        check(chat.fieldFocused(true) == Focus::Hold && chat.chatField(), "the focus after it holds and is the chat box");
        check(chat.settle() == Focus::Hold, "nothing more after the turn");

        // Back to stream blurs the box; the GamePad going away doesn't.
        check(chat.gamePadGone() == Do::Nothing && chat.mirror() && chat.chatField(), "the GamePad going leaves the box focused");
        check(!chat.reopen(false), "a tap on it with no GamePad gets the page's keyboard, the old way");
        check(chat.reopen(true) && chat.mode() == Mode::Chat, "a tap or A on it with the GamePad back brings the chat screen");
        check(!chat.reopen(true), "a tap with the chat screen up is not a reopen");
        chat.leave();
        chat.blurred();
        check(!chat.chatField() && !chat.reopen(true), "after a blur nothing is the chat box");

        check(chat.fieldFocused(true) == Focus::Wait && !chat.chatField(), "another field's focus waits");
        check(chat.settle() == Focus::Page && chat.mirror(), "with no start() it gets the page's keyboard after its turn");
        check(!chat.reopen(true), "a tap on that field reopens the page's keyboard, not the chat screen");
        chat.blurred();

        check(chat.fieldFocused(true) == Focus::Wait, "a focus that goes before its turn ends");
        chat.blurred();
        check(chat.settle() == Focus::Hold, "brings nothing");

        check(!chat.start(false) && chat.mirror(), "start() with no GamePad answers false");
        check(chat.fieldFocused(false) == Focus::Page && chat.chatField(), "the box then gets the page's keyboard at once, and is still known");
        check(chat.reopen(true) && chat.mode() == Mode::Chat, "so once a GamePad is there a tap on it brings the chat screen");
        chat.leave();

        chat.blurred();
        check(chat.fieldFocused(false) == Focus::Page && !chat.start(false) && chat.chatField(),
            "with no GamePad, start() after the focus in the same turn still marks the chat box");
        chat.settle();
        check(chat.pageLoading() == Do::Nothing && !chat.chatField(), "a page load forgets the chat box");

        GamePadChat off(false);
        check(off.fieldFocused(true) == Focus::Page && !off.start(true) && !off.reopen(true), "TWITCH_GAMEPAD_CHAT=0 keeps the page's keyboard everywhere");
    }
    printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
