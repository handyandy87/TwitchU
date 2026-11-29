// The chat screen's viewer half on the Mac: reading wiiu.chat.messages() JSON, laying lines out,
// deletions, the ring, a ten minute flood with the heap counted, the scroll state machine and its scroll bar.
// Widths come from a made-up font: 8 px a code point, 9 bold, 7 in a chip.

#include "GamePadChat.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>

using namespace TwitchTV;

// No pictures here unless a test sets one: every emote lays out as its chip.
// Until a test says an emote has its picture.
static std::string pictured;
cairo_surface_t* EmoteImages::get(const std::string& id) { return !pictured.empty() && id == pictured ? reinterpret_cast<cairo_surface_t*>(1) : nullptr; }

// Every allocation's size goes in front of it, so the test can tell what's live on the heap.
static size_t liveBytes = 0;

void* operator new(size_t size)
{
    size_t* block = static_cast<size_t*>(malloc(size + sizeof(size_t) * 2));
    if (!block)
        throw std::bad_alloc();
    block[0] = size;
    liveBytes += size;
    return block + 2;
}

void operator delete(void* pointer) noexcept
{
    if (!pointer)
        return;
    size_t* block = static_cast<size_t*>(pointer) - 2;
    liveBytes -= block[0];
    free(block);
}

void operator delete(void* pointer, size_t) noexcept
{
    operator delete(pointer);
}

static int failures = 0;
static size_t measured = 0;

static void check(bool ok, const char* name, const std::string& detail = { })
{
    printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name, detail.empty() ? "" : ": ", detail.c_str());
    if (!ok)
        ++failures;
}

static double fakeWidth(const char* text, size_t length, ChatFont font)
{
    ++measured;
    size_t points = 0;
    for (size_t i = 0; i < length; ++i)
        points += (static_cast<unsigned char>(text[i]) & 0xc0) != 0x80;
    return points * (font == ChatFont::Bold ? 9.0 : font == ChatFont::Chip ? 7.0 : 8.0);
}

static const ChatMeasure kMeasure = fakeWidth;

static std::vector<ChatLine> parse(const std::string& json)
{
    std::vector<ChatLine> lines;
    parseChatMessages(json, lines);
    return lines;
}

// Every piece inside the column and inside its text, every continuation row indented.
static bool fits(const ChatLine& line, std::string& why)
{
    for (size_t r = 0; r < line.rows.size(); ++r) {
        for (auto& piece : line.rows[r].pieces) {
            if (piece.x < 0 || piece.x + piece.width > ChatLayout::kChatWidth + 0.01) {
                why = "row " + std::to_string(r) + " piece at " + std::to_string(piece.x) + " width " + std::to_string(piece.width);
                return false;
            }
            const std::string& source = piece.kind == ChatPiece::Kind::Name ? line.name : line.text;
            if ((piece.kind == ChatPiece::Kind::Text || piece.kind == ChatPiece::Kind::Emote || piece.kind == ChatPiece::Kind::Name)
                && piece.start + piece.length > source.size()) {
                why = "piece past its text";
                return false;
            }
            if (r && piece.x < ChatText::kIndent) {
                why = "row " + std::to_string(r) + " not indented";
                return false;
            }
        }
    }
    return line.height == line.rows.size() * ChatText::kPitch + (line.reply ? ChatText::kReplyHeight : 0) || (why = "height", false);
}

static std::string message(int n, size_t length)
{
    std::string text = "msg " + std::to_string(n) + " Kappa";
    while (text.size() < length)
        text += " more words";
    text.resize(length);
    return "{\"id\":\"m" + std::to_string(n) + "\",\"login\":\"u" + std::to_string(n % 50) + "\",\"display\":\"U" + std::to_string(n % 50)
        + "\",\"text\":\"" + text + "\",\"emotes\":[{\"start\":" + std::to_string(5 + std::to_string(n).size()) + ",\"end\":"
        + std::to_string(9 + std::to_string(n).size()) + ",\"id\":\"25\"}]}";
}

static long heights(const ChatLog& log)
{
    long total = 0;
    for (size_t i = 0; i < log.size(); ++i)
        total += log.at(i).height;
    return total;
}

int main()
{
    {
        auto lines = parse(R"([{"id":"a","login":"zephyr_ok","display":"Zephyr_OK","color":"#1E90FF","badges":["subscriber","moderator","vip","broadcaster","glhf-pledge"],)"
                           R"("text":"\u65e5\u672c Kappa hi","emotes":[{"start":3,"end":7,"id":"25"}],"first":true,"reply":{"display":"Nova","text":"yo"},"deleted":false,"action":false,"extra":{"deep":[1,2,{"x":null}]}}])");
        check(lines.size() == 1, "one message read");
        const ChatLine& line = lines[0];
        check(line.id == "a" && line.login == "zephyr_ok" && line.name == "Zephyr_OK" && line.color == 0x1e90ff, "id, login, display and color");
        check(line.badges == (kBadgeSubscriber | kBadgeModerator | kBadgeVip | kBadgeBroadcaster), "the four badges, an unknown one ignored");
        check(line.first && line.reply && line.replyName == "Nova" && line.replyText == "yo", "first and reply");
        check(line.emotes.size() == 1 && line.text.substr(line.emotes[0].start, line.emotes[0].end - line.emotes[0].start) == "Kappa",
            "emote code points become bytes past CJK", line.emotes.empty() ? "none" : line.text.substr(line.emotes[0].start));
    }
    {
        auto lines = parse(R"([{"login":"b","text":"x","badges":["subscriber"],"badgeUrls":["https://static-cdn.jtvnw.net/badges/v1/a/2","http://static-cdn.jtvnw.net/badges/v1/b/2","https://evil.example/c","https://static-cdn.jtvnw.net/badges/v1/d/2"]},{"login":"n","text":"y","badges":["moderator"]}])");
        check(lines.size() == 2 && lines[0].badgeUrls.size() == 2 && lines[0].badgeUrls[1] == "https://static-cdn.jtvnw.net/badges/v1/d/2",
            "badge urls keep only Twitch's CDN over https");
        layoutChatLine(lines[0], ChatLayout::kChatWidth, kMeasure);
        layoutChatLine(lines[1], ChatLayout::kChatWidth, kMeasure);
        auto badgePieces = [](const ChatLine& line) {
            int n = 0;
            for (auto& piece : line.rows[0].pieces)
                n += piece.kind == ChatPiece::Kind::Badge;
            return n;
        };
        check(badgePieces(lines[0]) == 2 && badgePieces(lines[1]) == 1, "a badge piece for each picture, or for each shape when there are no pictures");
    }
    {
        auto lines = parse(R"([{"login":"dark","color":"#000080","text":"x"},{"login":"none","text":"y"},{"login":"bad","color":"red","text":"z"}])");
        check(lines.size() == 3, "three read");
        check(luminance(lines[0].color) > luminance(0x000080) && (luminance(lines[0].color) + 0.05) / (luminance(ChatText::kBackground) + 0.05) >= 4.5,
            "a too dark color is lightened until it reads");
        check(lines[1].color == readableNameColor(fallbackNameColor("none")) && lines[1].name == "none", "no color takes the fallback, no display the login");
        check(lines[2].color == readableNameColor(fallbackNameColor("bad")), "a color that isn't #rrggbb takes the fallback too");
    }
    {
        auto lines = parse(R"([{"text":"abcdef","emotes":[{"start":2,"end":3,"id":"x"},{"start":0,"end":2,"id":"y"},{"start":3,"end":4,"id":"o"},{"start":4,"end":40,"id":"p"},{"start":5,"end":5,"id":""}]}])");
        check(lines.size() == 1 && lines[0].emotes.size() == 2 && lines[0].emotes[0].id == "y" && lines[0].emotes[1].id == "o",
            "overlapping, out of range and empty emotes are dropped",
            std::to_string(lines.empty() ? 0 : lines[0].emotes.size()));
        auto odd = parse(R"([{"text":"aa bb cc","emotes":[{"start":0,"end":1,"id":"../x"},{"start":3,"end":4,"id":"a/b"},{"start":6,"end":7,"id":"ok_1"}]}])");
        check(odd.size() == 1 && odd[0].emotes.size() == 1 && odd[0].emotes[0].id == "ok_1",
            "an emote whose id isn't plain is dropped", std::to_string(odd.empty() ? 0 : odd[0].emotes.size()));
        std::vector<ChatLine> some;
        check(!parseChatMessages(R"([{"text":"ok"},{"text":)", some) && some.size() == 1, "broken JSON keeps what came before it");
        check(!parseChatMessages("nope", some) && !parseChatMessages("{}", some), "not an array is refused");
        std::string many = "[";
        for (int i = 0; i < 200; ++i)
            many += std::string(i ? "," : "") + "{\"text\":\"t\"}";
        check(parse(many + "]").size() == kChatBatchMost, "a batch stops at 64");
        auto broken = parse("[{\"display\":\"bad\xff\",\"text\":\"a\\u0001b\\ud800c\xc3\"}]");
        check(broken.size() == 1 && broken[0].text == "a b\xef\xbf\xbd" "c\xef\xbf\xbd" && broken[0].name == "bad\xef\xbf\xbd", "control, lone surrogate and broken bytes are cleaned",
            broken.empty() ? "" : broken[0].text);
    }
    {
        // Layout: wraps, the hanging indent, long words, emoji, piles of marks, RTL and CJK.
        const char* texts[] = {
            "short",
            "a message long enough that it has to wrap onto a second row and then a third row and then it keeps going past the third row with more words to go",
            nullptr,
            "\\ud83d\\udc68\\u200d\\ud83d\\udc69\\u200d\\ud83d\\udc67\\u200d\\ud83d\\udc66\\ud83d\\udc4d\\ud83c\\udffd\\ud83c\\uddef\\ud83c\\uddf5",
            nullptr,
            "\\u0645\\u0631\\u062d\\u0628\\u0627 \\u0628\\u0627\\u0644\\u062c\\u0645\\u064a\\u0639 \\u05e9\\u05dc\\u05d5\\u05dd \\u202e reversed \\u202c and \\u200f marks",
            "\\u65e5\\u672c\\u8a9e\\u306e\\u30c1\\u30e3\\u30c3\\u30c8\\u65e5\\u672c\\u8a9e\\u306e\\u30c1\\u30e3\\u30c3\\u30c8\\u65e5\\u672c\\u8a9e\\u306e\\u30c1\\u30e3\\u30c3\\u30c8\\u65e5\\u672c\\u8a9e\\u306e\\u30c1\\u30e3\\u30c3\\u30c8\\u65e5\\u672c\\u8a9e\\u306e\\u30c1\\u30e3\\u30c3\\u30c8\\u65e5\\u672c\\u8a9e\\u306e\\u30c1\\u30e3\\u30c3\\u30c8\\u65e5\\u672c\\u8a9e\\u306e\\u30c1\\u30e3\\u30c3\\u30c8\\u65e5\\u672c\\u8a9e\\u306e\\u30c1\\u30e3\\u30c3\\u30c8\\u65e5\\u672c\\u8a9e",
        };
        std::string longWord(3000, 'w');
        std::string marks = "Z";
        for (int i = 0; i < 400; ++i)
            marks += "\\u0301";
        marks += "a";
        texts[2] = longWord.c_str();
        texts[4] = marks.c_str();
        const char* names[] = { "plain", "wraps", "long word", "emoji", "combining marks", "right to left", "CJK" };
        for (size_t t = 0; t < sizeof(texts) / sizeof(texts[0]); ++t) {
            auto lines = parse(std::string("[{\"login\":\"x\",\"display\":\"x\",\"badges\":[\"vip\"],\"first\":true,\"text\":\"") + texts[t] + "\"}]");
            if (lines.empty()) {
                check(false, names[t], "not read");
                continue;
            }
            measured = 0;
            layoutChatLine(lines[0], ChatLayout::kChatWidth, kMeasure);
            std::string why;
            bool ok = fits(lines[0], why);
            bool bounded = measured <= countPoints(lines[0].text) + 8;
            check(ok && bounded && !lines[0].rows.empty(), names[t],
                std::to_string(lines[0].rows.size()) + " rows, " + std::to_string(measured) + " measures" + (why.empty() ? "" : ", " + why));
        }
        auto wrapped = parse(R"([{"display":"x","text":"one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen twenty more words here"}])");
        layoutChatLine(wrapped[0], 300, kMeasure);
        check(wrapped[0].rows.size() > 2 && wrapped[0].rows[1].pieces[0].x == ChatText::kIndent, "rows after the first hang at the indent",
            std::to_string(wrapped[0].rows.size()));
        auto family = parse(R"([{"display":"x","text":"\ud83d\udc68\u200d\ud83d\udc69\u200d\ud83d\udc67"}])");
        size_t end = clusterEnd(family[0].text, 0);
        check(end == family[0].text.size(), "a joined emoji family is one cluster", std::to_string(end) + " of " + std::to_string(family[0].text.size()));
        std::string pile = "Z";
        for (int i = 0; i < 100; ++i)
            pile += "\xcc\x81";
        check(countPoints(pile.substr(0, clusterEnd(pile, 0))) == ChatText::kClusterMost, "a pile of marks breaks at 32 code points");
        auto narrow = parse(R"([{"display":"someone","text":"Kappa","emotes":[{"start":0,"end":4,"id":"25"}],"action":true}])");
        layoutChatLine(narrow[0], 40, kMeasure);
        std::string why;
        bool inside = true;
        for (auto& row : narrow[0].rows)
            for (auto& piece : row.pieces)
                inside &= piece.x + piece.width <= 40.01;
        check(inside, "a name and emote wider than a narrow column stay inside it");
    }
    {
        // Deletions and clears.
        ChatLog log;
        auto lines = parse(R"([{"id":"1","login":"a","text":"one"},{"id":"2","login":"b","text":"a long message that wraps onto more than one row in a narrow column for sure"},{"id":"3","login":"a","text":"three"}])");
        addChatMessages(log, lines, 200, kMeasure);
        long before = log.height();
        auto gone = parse(R"([{"deleted":true,"id":"2"}])");
        addChatMessages(log, gone, 200, kMeasure);
        check(log.size() == 3 && log.at(1).deleted && log.at(1).text.empty() && log.at(1).emotes.empty() && log.height() < before && log.height() == heights(log),
            "a deletion by id empties that line and its height follows");
        auto user = parse(R"([{"deleted":true,"login":"a"}])");
        uint32_t serial = log.at(0).serial;
        addChatMessages(log, user, 200, kMeasure);
        check(log.at(0).deleted && log.at(2).deleted && log.at(0).serial != serial && log.height() == heights(log), "a deletion by login takes all of that user's");
        auto all = parse(R"([{"deleted":true}])");
        auto added = addChatMessages(log, all, 200, kMeasure);
        check(added.cleared && log.size() == 0 && log.height() == 0, "a deletion with neither clears the log");
        auto none = parse(R"([{"deleted":true,"id":"nothere"}])");
        addChatMessages(log, none, 200, kMeasure);
        check(log.size() == 0, "a deletion of nothing adds nothing");
    }
    {
        // The ring wraps and keeps its total height right.
        GamePadChat chat(true);
        chat.start(true);
        for (int n = 0; n < 1000; n += 25) {
            std::string json = "[";
            for (int k = n; k < n + 25; ++k)
                json += std::string(k > n ? "," : "") + message(k, 20 + (k * 37) % 300);
            chat.messages(json + "]", kMeasure);
        }
        const ChatLog& log = chat.log();
        check(log.size() == ChatLog::kKeep && log.at(0).id == "m700" && log.at(log.size() - 1).id == "m999", "the ring keeps the newest 300 of 1,000");
        check(log.height() == heights(log), "the ring's height is its lines' heights", std::to_string(log.height()) + " vs " + std::to_string(heights(log)));
        chat.update(R"({"channel":"A","login":"a","live":true})");
        chat.messages("[" + message(1, 10) + "]", kMeasure);
        chat.update(R"({"channel":"B","login":"b","live":true})");
        check(chat.log().size() == 0, "another channel starts the log over");
    }
    {
        // A flood: 20 messages a second for 10 minutes, two a 100 ms frame, as long as they get.
        GamePadChat chat(true);
        chat.start(true);
        size_t afterFill = 0, most = 0, ringMost = 0;
        int n = 0;
        for (int frame = 0; frame < 6000; ++frame) {
            std::string json = "[" + message(n, 10 + (n * 131) % 491) + "," + message(n + 1, 10 + ((n + 1) * 131) % 491) + "]";
            n += 2;
            chat.messages(json, kMeasure);
            if (frame == 300)
                afterFill = liveBytes;
            if (frame > 300) {
                most = std::max(most, liveBytes);
                ringMost = std::max(ringMost, chat.log().bytes());
            }
        }
        check(n == 12000 && chat.log().size() == ChatLog::kKeep, "12,000 messages went through the ring");
        check(most <= afterFill + afterFill / 4, "the heap stays flat after the ring fills",
            std::to_string(afterFill) + " after the fill, " + std::to_string(most) + " at most");
        check(ringMost <= 2 * 1024 * 1024, "ring and layouts under 2 MB", std::to_string(ringMost) + " bytes at most");
    }
    {
        // The scroll state machine.
        ChatScroll scroll;
        scroll.added(3, 63, 0);
        check(scroll.offset() == 0 && scroll.atBottom() && !scroll.pill(), "at the bottom new lines just scroll in");
        scroll.touchDown(200);
        scroll.added(2, 42, 1000);
        check(scroll.offset() == 42 && scroll.unseen() == 2, "a finger down holds the view: new lines push the offset up");
        scroll.touchMove(205, 1000);
        check(!scroll.dragging() && scroll.offset() == 42, "less than 12 px is no drag");
        scroll.touchMove(242, 1000);
        check(scroll.dragging() && scroll.offset() == 42 + 30, "past the slop it drags, the slop left out", std::to_string(scroll.offset()));
        check(!scroll.touchUp() && scroll.offset() == 72 && scroll.pill(), "a drag lifts where it is, the pill up");
        scroll.added(1, 21, 1000);
        check(scroll.offset() == 93 && scroll.unseen() == 3, "scrolled up, the view stays put and counts what came");
        scroll.touchDown(300);
        scroll.touchMove(100, 1000);
        check(scroll.offset() == 0 && !scroll.pill(), "dragging past the newest stops at the bottom and the count goes");
        scroll.touchUp();
        check(scroll.atBottom(), "lifted at the bottom it follows again");
        scroll.added(1, 21, 1000);
        check(scroll.offset() == 0, "and new lines scroll in again");
        scroll.touchDown(100);
        scroll.touchMove(5000, 120);
        check(scroll.offset() == 120, "the drag stops at the oldest line");
        scroll.touchUp();
        scroll.touchDown(300);
        scroll.added(4, 84, 1000);
        check(scroll.touchUp() && scroll.offset() == 204, "a tap while scrolled up stays scrolled up");
        scroll.clamp(50);
        check(scroll.offset() == 50, "fewer lines bring the offset down with them");
        scroll.touchDown(250);
        scroll.added(1, 21, 1000);
        scroll.touchUp();
        scroll.jump();
        check(scroll.atBottom() && !scroll.pill() && scroll.unseen() == 0, "the pill jumps back to the newest");
        ChatScroll held;
        held.touchDown(250);
        held.added(5, 105, 1000);
        check(held.offset() == 105, "held at the bottom, lines don't scroll in under the finger");
        check(held.touchUp() && held.offset() == 0 && held.atBottom(), "lifting a tap from the bottom follows the newest again");

        // Through GamePadChat: touches in the chat area, the pill's tap.
        GamePadChat chat(true);
        chat.start(true);
        for (int k = 0; k < 40; ++k)
            chat.messages("[" + message(k, 60) + "]", kMeasure);
        chat.tap(400, 200, false);
        chat.drag(400, 320);
        chat.lift();
        check(chat.scroll().offset() == 108, "a drag on the chat scrolls it", std::to_string(chat.scroll().offset()));
        chat.messages("[" + message(41, 60) + "]", kMeasure);
        check(chat.scroll().pill(), "a new line while scrolled up shows the pill");
        uint32_t changes = chat.changes();
        chat.tap(ChatLayout::kPill.x + 10, ChatLayout::kPill.y + 10, false);
        chat.lift();
        check(chat.scroll().atBottom() && chat.changes() != changes, "a tap on the pill goes back to the newest and redraws");
        chat.tap(ChatLayout::kSendBar.x + 10, ChatLayout::kSendBar.y + 10, true);
        chat.drag(400, 100);
        chat.lift();
        check(chat.scroll().atBottom(), "a touch that started on the Send bar doesn't scroll");
    }
    {
        // The left stick and B, with no touch.
        GamePadChat chat(true);
        chat.start(true);
        for (int k = 0; k < 40; ++k)
            chat.messages("[" + message(k, 60) + "]", kMeasure);
        check(chat.stickScroll(0, 1000) && chat.scroll().atBottom(), "stick: centered it holds the chat and scrolls nothing");
        chat.stickScroll(1, 1000 + 1000.0 / 60);
        double up = chat.scroll().offset();
        check(std::abs(up - GamePadChat::kStickPixels) < 0.01, "stick: up at full tilt scrolls a frame's pixels toward older lines", std::to_string(up));
        chat.stickScroll(0.1, 1000 + 3000.0 / 60);
        check(chat.scroll().offset() == up, "stick: inside the dead zone nothing moves");
        chat.stickScroll(-1, 1000 + 4000.0 / 60);
        check(chat.scroll().offset() < up, "stick: down scrolls back toward the newest");
        for (int k = 0; k < 400; ++k)
            chat.stickScroll(1, 2000 + k * 1000.0 / 60);
        check(chat.scroll().offset() == chat.scrollMost(), "stick: holding up stops at the oldest line");
        check(chat.scrollBarAlpha() > 0 || chat.scroll().offset() > 0, "stick: the scroll bar is woken");
        uint32_t changes = chat.changes();
        chat.stickScroll(-1, 90000);
        chat.stickScroll(-1, 90000 + 1000.0 / 60);
        check(chat.scroll().offset() < chat.scrollMost() && chat.scroll().changes() != 0 && chat.changes() >= changes, "stick: a stall after a long gap scrolls at most kStickMostFrames");
        chat.pressA(false);
        check(chat.mode() == GamePadChat::Mode::Compose && !chat.stickScroll(1, 91000), "stick: in compose the chat doesn't take it");
        chat.pressMinus();
        check(chat.grid() && chat.pressB() == GamePadChat::Do::Nothing && !chat.grid() && chat.mode() == GamePadChat::Mode::Compose, "B: on the emote grid closes the grid and stays in compose");
        chat.typed("hi");
        check(chat.pressB() == GamePadChat::Do::Nothing && chat.mode() == GamePadChat::Mode::Compose && chat.draft() == "hi", "B: with text typed it is left to the keys");
        chat.typed("");
        check(chat.pressB() == GamePadChat::Do::HideKeyboard && chat.mode() == GamePadChat::Mode::Chat, "B: in empty compose takes the keys down to the chat view");
        check(chat.pressB() == GamePadChat::Do::Nothing && chat.mode() == GamePadChat::Mode::Off, "B: in the chat view goes back to the stream");
        check(chat.pressB() == GamePadChat::Do::Nothing && chat.mode() == GamePadChat::Mode::Off, "B: with the chat screen off does nothing");
    }
    {
        using namespace ChatLayout;
        auto bottom = [](const ChatThumb& t) { return t.y + t.length; };
        double view = kChatBottom - kChatTop;
        check(!chatThumb(0, 0, view, kTrackTop, kTrackHeight, kThumbShortest).shown, "scroll bar: none while every line fits");
        ChatThumb live = chatThumb(0, 600, view, kTrackTop, kTrackHeight, kThumbShortest);
        check(live.shown && std::abs(bottom(live) - (kTrackTop + kTrackHeight)) < 0.01, "scroll bar: at the live end the thumb sits on the track's bottom");
        check(std::abs(live.length - kTrackHeight * view / (600 + view)) < 0.01, "scroll bar: its length is the view's share of all the lines",
            std::to_string(live.length));
        ChatThumb back = chatThumb(500, 1000, view, kTrackTop, kTrackHeight, kThumbShortest);
        check(bottom(back) < kTrackTop + kTrackHeight - 50 && back.y > kTrackTop, "scroll bar: scrolled back halfway the thumb is off the bottom, mid track");
        ChatThumb top = chatThumb(1000, 1000, view, kTrackTop, kTrackHeight, kThumbShortest);
        check(std::abs(top.y - kTrackTop) < 0.01, "scroll bar: at the oldest line it's at the top");
        ChatThumb tiny = chatThumb(0, 100000, view, kTrackTop, kTrackHeight, kThumbShortest);
        check(tiny.length == kThumbShortest, "scroll bar: never shorter than 64 px");

        // Scrolled back, new lines push the offset up by their height so the view holds; the thumb
        // goes up and gets shorter.
        GamePadChat chat(true);
        chat.start(true);
        std::string json = "[";
        for (int n = 0; n < 40; ++n)
            json += (n ? "," : "") + message(n, 60);
        chat.messages(json + "]", kMeasure);
        chat.frame(1000);
        check(chat.scrollBarAlpha() == 0, "scroll bar: hidden before any scroll");
        chat.tap(400, 200, false);
        chat.drag(400, 320);
        chat.frame(1000 + ChatScrollFade::kFadeMs / 2);
        check(chat.scrollBarAlpha() > 0.3 && chat.scrollBarAlpha() < 0.7 && chat.scrollBarFading(), "scroll bar: fades in on a drag",
            std::to_string(chat.scrollBarAlpha()));
        chat.lift();
        double lifted = 1000 + ChatScrollFade::kFadeMs / 2;
        chat.frame(lifted + ChatScrollFade::kFadeMs);
        check(chat.scrollBarAlpha() == 1, "scroll bar: shown in full");
        ChatThumb before = chatThumb(chat.scroll().offset(), chat.scrollMost(), view, kTrackTop, kTrackHeight, kThumbShortest);
        double offset = chat.scroll().offset();
        auto added = chat.messages("[" + message(41, 60) + "," + message(42, 60) + "]", kMeasure);
        ChatThumb after = chatThumb(chat.scroll().offset(), chat.scrollMost(), view, kTrackTop, kTrackHeight, kThumbShortest);
        check(std::abs(chat.scroll().offset() - offset - added.height) < 0.01, "scroll bar: new lines scrolled back keep the view where it was");
        check(after.y < before.y && after.length < before.length, "scroll bar: and the thumb moves up and gets shorter",
            std::to_string(before.y) + "/" + std::to_string(before.length) + " to " + std::to_string(after.y) + "/" + std::to_string(after.length));
        chat.frame(lifted + ChatScrollFade::kHoldMs - 1);
        check(chat.scrollBarAlpha() == 1, "scroll bar: held a second after the finger came up");
        uint32_t changes = chat.changes();
        chat.frame(lifted + ChatScrollFade::kHoldMs + ChatScrollFade::kFadeMs / 2);
        check(chat.scrollBarAlpha() > 0.3 && chat.scrollBarAlpha() < 0.7 && chat.changes() != changes, "scroll bar: then fades out, a redraw for each step",
            std::to_string(chat.scrollBarAlpha()));
        chat.frame(lifted + ChatScrollFade::kHoldMs + ChatScrollFade::kFadeMs + 1);
        check(chat.scrollBarAlpha() == 0 && !chat.scrollBarFading(), "scroll bar: and is gone");
        ChatScrollFade fade;
        fade.wake(0);
        double out = ChatScrollFade::kHoldMs + ChatScrollFade::kFadeMs * 1.25;
        double was = fade.alpha(out);
        fade.wake(out);
        check(std::abs(fade.alpha(out) - was) < 0.01 && fade.alpha(out + ChatScrollFade::kFadeMs) == 1, "scroll bar: a scroll while it fades out brings it back from where it was");
    }
    {
        // Emotes the way the page sends them: code point ranges past multi-byte text, with whole ids.
        const std::string whole = "emotesv2_0123456789abcdef0123456789abcdef";
        const std::string other = "emotesv2_fedcba9876543210fedcba9876543210";
        GamePadChat chat(true);
        chat.start(true);
        chat.emotes(R"({"list":"global","emotes":[{"id":"25","name":"Kappa"}]})");
        std::string json = R"([{"id":"e1","login":"viewer","text":"héllo 日本 Kappa lanternHype otherSub","emotes":[)"
            R"({"start":9,"end":13,"id":"25"},{"start":15,"end":25,"id":")" + whole + R"("},)"
            R"({"start":27,"end":34,"id":")" + other + R"("}]}])";
        chat.messages(json, kMeasure);
        const ChatLine& line = chat.log().at(chat.log().size() - 1);
        auto named = [&](size_t k) { return line.text.substr(line.emotes[k].start, line.emotes[k].end - line.emotes[k].start); };
        check(line.emotes.size() == 3 && named(0) == "Kappa" && named(1) == "lanternHype" && named(2) == "otherSub",
            "emotes: code point ranges land on their names past multi-byte text");
        check(line.emotes.size() == 3 && line.emotes[0].id == "25" && line.emotes[1].id == whole, "emotes: ids stay as sent");
        check(line.emotes.size() == 3 && line.emotes[2].id == other && emoteIdOk(line.emotes[2].id),
            "emotes: a whole id in no list stays, and gets fetched by id like the TV does");
        int pieces = 0;
        for (auto& row : line.rows) {
            for (auto& piece : row.pieces)
                pieces += piece.kind == ChatPiece::Kind::Emote;
        }
        check(pieces == 3, "emotes: each one lays out as an emote piece");
        auto counts = chat.emoteCounts();
        check(counts.seen == 3, "emotes: counted for the log");
    }
    {
        // A filler that leaves the chip too wide for the first row but the picture not.
        auto json = [](int filler) {
            return "[{\"id\":\"p\",\"login\":\"viewer\",\"text\":\"" + std::string(filler, 'a') + " ChipChipChipChip\",\"emotes\":[{\"start\":"
                + std::to_string(filler + 1) + ",\"end\":" + std::to_string(filler + 16) + ",\"id\":\"pic\"}]}]";
        };
        int filler = 0;
        for (int n = 1; n < 80 && !filler; ++n) {
            pictured.clear();
            auto chip = parse(json(n));
            layoutChatLine(chip[0], ChatLayout::kChatWidth, kMeasure);
            pictured = "pic";
            auto image = parse(json(n));
            layoutChatLine(image[0], ChatLayout::kChatWidth, kMeasure);
            pictured.clear();
            if (chip[0].rows.size() == 2 && image[0].rows.size() == 1)
                filler = n;
        }
        check(filler > 0, "pictures: a line exists that wraps with its chip and not with its picture");
        GamePadChat chat(true);
        chat.start(true);
        chat.messages(json(filler), kMeasure);
        const ChatLine& line = chat.log().at(0);
        uint16_t before = line.height;
        double mostBefore = chat.scrollMost();
        check(line.rows.size() == 2 && chat.log().height() == before, "pictures: the line is stored as its chip lays out");
        unsigned laid = chatLayoutCount();
        check(chat.imagesArrived(kMeasure) == 0 && chatLayoutCount() == laid, "pictures: nothing arrived for this line, no layout runs");
        pictured = "pic";
        check(chat.imagesArrived(kMeasure) == 1 && chatLayoutCount() == laid + 1, "pictures: the line with a new picture is laid out once");
        check(line.rows.size() == 1 && line.height == before - ChatText::kPitch, "pictures: it has the rows its picture needs");
        check(chat.log().height() == heights(chat.log()) && chat.scrollMost() == mostBefore - ChatText::kPitch,
            "pictures: the log's height and the scroll range follow the new height");
        laid = chatLayoutCount();
        check(chat.imagesArrived(kMeasure) == 0 && chatLayoutCount() == laid, "pictures: a second pass lays out nothing");
        pictured.clear();
        check(chat.imagesArrived(kMeasure) == 1 && line.rows.size() == 2 && chat.log().height() == heights(chat.log()),
            "pictures: a picture that leaves the cache puts the chip's rows back");

        ChatNarrowLayout narrow;
        narrow.begin();
        laid = chatLayoutCount();
        const auto& first = narrow.get(line, 160, kMeasure);
        check(chatLayoutCount() == laid + 1 && first.height == first.rows.size() * ChatText::kPitch, "narrow: a line is laid out the first time");
        narrow.begin();
        narrow.get(line, 160, kMeasure);
        narrow.get(line, 160, kMeasure);
        check(chatLayoutCount() == laid + 1, "narrow: draws after that lay out nothing");
        narrow.get(line, 200, kMeasure);
        check(chatLayoutCount() == laid + 2, "narrow: another width lays out again");
        pictured = "pic";
        narrow.get(line, 200, kMeasure);
        check(chatLayoutCount() == laid + 3, "narrow: a new picture lays out again");
        for (int n = 0; n < 200; ++n) {
            chat.messages(message(n, 40), kMeasure);
            narrow.get(chat.log().at(chat.log().size() - 1), 160, kMeasure);
        }
        narrow.begin();
        check(narrow.size() <= ChatNarrowLayout::kMost + 1, "narrow: the table stays small");
        pictured.clear();
    }
    printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
