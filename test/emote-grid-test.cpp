// The emote grid on the Mac: the list JSON, the grid's tiles and scrolling, the paste rules, the
// grid inside GamePadChat, Recent's file, the size-capped LRU for tiles and card files, the fetch
// queue, one picture's trip with a fake network and card, PNGs that have to be refused, JPEGs, and
// channel pictures' keys.

#include "EmoteCache.h"
#include "EmoteGrid.h"
#include "EmoteImages.h"
#include "EmotePng.h"
#include "EmoteWork.h"
#include "GamePadChat.h"

#include <cstdio>
#include <png.h>
#include <jpeglib.h>

#include <cmath>
#include <cstring>
#include <map>
#include <set>

using namespace TwitchTV;
using Do = GamePadChat::Do;
using Tab = EmotePicker::Tab;
using Touch = EmotePicker::Touch;
using Result = EmoteFetchQueue::Result;

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    if (!ok)
        ++failures;
}

static std::string emoteList(const char* list, int count, const char* reason = "")
{
    std::string json = std::string("{\"list\":\"") + list + "\",\"emotes\":[";
    for (int n = 0; n < count; ++n)
        json += std::string(n ? "," : "") + "{\"id\":\"" + std::to_string(1000 + n) + "\",\"name\":\"" + list + std::to_string(n)
            + "\",\"set\":\"0\",\"owner\":\"\",\"type\":\"globals\"}";
    return json + "],\"reason\":\"" + reason + "\"}";
}

// The middle of tile index's cell in the grid, scrolled to the top.
static void tileCenter(int index, int& x, int& y)
{
    using namespace EmoteLayout;
    x = kLeft + (index % kColumns) * kPitch + kPitch / 2;
    y = kTop + (index / kColumns) * kPitch + kPitch / 2;
}

// One emote's trip, from its own URL.
template<typename Card>
static EmoteLoad loadEmote(const std::string& id, Media::Fetcher& fetcher, Card& card, const std::atomic<bool>& stop, bool onCard = true)
{
    return loadPicture(id, emoteImageURL(id), fetcher, card, stop, onCard);
}

// A 4x1 PNG of rows' bytes with a palette, a tRNS or neither, through libpng's writer.
static std::vector<uint8_t> makeRawPng(int type, int depth, std::vector<uint8_t> row, const std::vector<png_color>& palette = { }, std::vector<uint8_t> clear = { })
{
    std::vector<uint8_t> out;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png_create_info_struct(png);
    png_set_write_fn(png, &out, [](png_structp p, png_bytep bytes, png_size_t length) {
        auto* to = static_cast<std::vector<uint8_t>*>(png_get_io_ptr(p));
        to->insert(to->end(), bytes, bytes + length);
    }, nullptr);
    png_set_IHDR(png, info, 4, 1, depth, type, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    if (!palette.empty())
        png_set_PLTE(png, info, palette.data(), static_cast<int>(palette.size()));
    if (!clear.empty())
        png_set_tRNS(png, info, clear.data(), static_cast<int>(clear.size()), nullptr);
    png_write_info(png, info);
    png_write_row(png, row.data());
    png_write_end(png, nullptr);
    png_destroy_write_struct(&png, &info);
    return out;
}

// A PNG of width x height in memory, through libpng's own writer.
static std::vector<uint8_t> makePng(int width, int height)
{
    std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
    for (size_t i = 0; i < rgba.size(); i += 4) {
        rgba[i] = 200;
        rgba[i + 1] = 100;
        rgba[i + 2] = 50;
        rgba[i + 3] = (i / 4) % 2 ? 255 : 128;
    }
    png_image image;
    memset(&image, 0, sizeof(image));
    image.version = PNG_IMAGE_VERSION;
    image.width = width;
    image.height = height;
    image.format = PNG_FORMAT_RGBA;
    png_alloc_size_t size = 0;
    png_image_write_to_memory(&image, nullptr, &size, 0, rgba.data(), 0, nullptr);
    std::vector<uint8_t> out(size);
    if (!png_image_write_to_memory(&image, out.data(), &size, 0, rgba.data(), 0, nullptr))
        out.clear();
    out.resize(size);
    return out;
}

struct FakeCard {
    std::map<std::string, std::vector<uint8_t>> files;
    int reads { 0 };
    int writes { 0 };
    int removes { 0 };
    bool read(const std::string& id, std::vector<uint8_t>& bytes)
    {
        ++reads;
        auto at = files.find(id);
        if (at == files.end())
            return false;
        bytes = at->second;
        return true;
    }
    // False keeps every write off the card, the way a deep writer queue does.
    bool takes { true };
    bool write(const std::string& id, const std::vector<uint8_t>& bytes)
    {
        if (!takes)
            return false;
        files[id] = bytes;
        ++writes;
        return true;
    }
    void remove(const std::string& id)
    {
        files.erase(id);
        ++removes;
    }
};

// Answers by emote id from a script: each id's statuses in order, then 200 with good bytes.
// A width x height JPEG, red on the left half and blue on the right, gray when gray is set.
static std::vector<uint8_t> makeJpeg(int width, int height, bool gray = false, bool progressive = false)
{
    jpeg_compress_struct info { };
    jpeg_error_mgr errors { };
    info.err = jpeg_std_error(&errors);
    jpeg_create_compress(&info);
    unsigned char* out = nullptr;
    unsigned long size = 0;
    jpeg_mem_dest(&info, &out, &size);
    info.image_width = width;
    info.image_height = height;
    info.input_components = gray ? 1 : 3;
    info.in_color_space = gray ? JCS_GRAYSCALE : JCS_RGB;
    jpeg_set_defaults(&info);
    jpeg_set_quality(&info, 95, TRUE);
    if (progressive)
        jpeg_simple_progression(&info);
    jpeg_start_compress(&info, TRUE);
    std::vector<uint8_t> row(static_cast<size_t>(width) * 3);
    while (info.next_scanline < info.image_height) {
        for (int x = 0; x < width; ++x) {
            if (gray)
                row[x] = 128;
            else {
                row[x * 3] = x < width / 2 ? 220 : 20;
                row[x * 3 + 1] = 20;
                row[x * 3 + 2] = x < width / 2 ? 20 : 220;
            }
        }
        JSAMPROW rows[1] = { row.data() };
        jpeg_write_scanlines(&info, rows, 1);
    }
    jpeg_finish_compress(&info);
    std::vector<uint8_t> bytes(out, out + size);
    jpeg_destroy_compress(&info);
    free(out);
    return bytes;
}

static bool near(uint32_t pixel, uint32_t want)
{
    for (int shift = 0; shift < 32; shift += 8) {
        int a = (pixel >> shift) & 0xff, b = (want >> shift) & 0xff;
        if (std::abs(a - b) > 12)
            return false;
    }
    return true;
}

struct FakeNetwork final : Media::Fetcher {
    std::map<std::string, std::vector<int>> script;
    std::map<std::string, std::vector<uint8_t>> bodies;
    std::vector<uint8_t> good;
    std::vector<std::string> asked;
    // An error to send with a 200, as a transfer cut short does.
    std::map<std::string, std::string> errors;
    Media::Response get(const std::string& url, const std::atomic<bool>&) override
    {
        // An emote's id, or a channel picture's whole URL.
        static const char kEmotes[] = "https://static-cdn.jtvnw.net/emoticons/v2/";
        std::string id = url;
        if (!url.compare(0, strlen(kEmotes), kEmotes)) {
            id = url.substr(strlen(kEmotes));
            id = id.substr(0, id.find('/'));
        }
        asked.push_back(id);
        Media::Response response;
        auto& statuses = script[id];
        if (!statuses.empty()) {
            response.status = statuses.front();
            statuses.erase(statuses.begin());
        } else
            response.status = 200;
        if (response.status == 0)
            response.error = "couldn't connect";
        if (response.status == 200)
            response.body = bodies.count(id) ? bodies[id] : good;
        if (errors.count(id))
            response.error = errors[id];
        return response;
    }
};

int main()
{
    using namespace EmoteLayout;

    // The layout: 14 by 3 tiles of 52 on a 60 pitch, under the tab row and over the keys.
    check(kColumns * kPitch <= ChatLayout::kWidth && kLeft >= 0, "14 columns fit across the GamePad");
    check(kTop + kRows * kPitch == ChatLayout::kKeysTop && kTop >= kTabHeight, "3 rows sit between the tab row and the keys");
    check(kAbc.width >= 56 && kTabs[0].width >= 56, "the tabs and ABC are at least 56 px wide");

    // The list JSON.
    {
        std::string list, reason;
        std::vector<Emote> emotes;
        check(parseEmoteList(emoteList("global", 3), list, emotes, reason) && list == "global" && emotes.size() == 3 && emotes[1].name == "global1",
            "a global list reads, its other fields skipped");
        check(parseEmoteList(R"({"list":"channel","emotes":[],"reason":"http 401"})", list, emotes, reason) && list == "channel" && emotes.empty()
                && reason == "http 401",
            "an empty list keeps its reason");
        check(!parseEmoteList(R"({"list":"subs","emotes":[],"reason":""})", list, emotes, reason), "a list other than global or channel is refused");
        check(!parseEmoteList("{\"list\":\"global\",\"emotes\":[{\"id\":", list, emotes, reason), "cut-off JSON is refused");
        check(parseEmoteList(R"({"list":"global","emotes":[{"id":"../x","name":"A"},{"id":"1","name":"has space"},{"id":"2","name":""},{"id":"emotesv2_abc","name":"Ok","extra":{"a":[1]}}],"reason":""})",
                  list, emotes, reason)
                && emotes.size() == 1 && emotes[0].id == "emotesv2_abc",
            "ids that can't name a file, names with spaces or none are dropped, extra fields skipped");
    }

    // The grid's tiles and scrolling.
    {
        EmotePicker picker;
        check(picker.list(emoteList("global", 100)) && picker.arrived(Tab::Global) && !picker.arrived(Tab::Channel), "the global list arrives");
        picker.show();
        check(picker.open() && picker.tab() == Tab::Global, "with no Recent and no Channel the grid opens on Global");
        check(picker.rows() == 8 && picker.scrollMost() == 8 * kPitch - 3 * kPitch, "100 emotes are 8 rows, 5 past the view");
        int x, y;
        tileCenter(15, x, y);
        check(picker.tileAt(x, y) == 15, "a tile's middle is that tile");
        check(picker.tileAt(kLeft + 1, kTop + 1) == -1, "the gap round a tile is no tile");
        check(picker.tileAt(x, kTop - 5) == -1, "above the grid is no tile");

        // A drag inside the slop still picks.
        tileCenter(3, x, y);
        picker.touchDown(x, y);
        picker.touchMove(x, y + kSlop);
        check(picker.touchUp() == Touch::Picked && picker.picked().name == "global3", "a lift within 12 px of the press picks the tile");
        // Past the slop it scrolls instead.
        tileCenter(30, x, y);
        picker.touchDown(x, y);
        check(picker.touchMove(x, y - (kSlop + 1)) == Touch::Changed && picker.offset() == kSlop + 1, "13 px up scrolls the grid by 13");
        picker.touchMove(x, y - 100);
        check(picker.offset() == 100, "the scroll follows the finger");
        check(picker.touchUp() == Touch::Nothing, "a lift after a scroll picks nothing");
        tileCenter(0, x, y);
        picker.touchDown(x, y);
        picker.touchMove(x, y - 5000);
        picker.touchUp();
        check(picker.offset() == picker.scrollMost(), "the scroll stops at the last row");
        picker.touchDown(x, y);
        picker.touchMove(x, y + 5000);
        picker.touchUp();
        check(picker.offset() == 0, "and at the first");
        // Scrolled 60, the top-left tile is the second row's first.
        picker.touchDown(x, y);
        picker.touchMove(x, y - kPitch);
        picker.touchUp();
        check(picker.tileAt(x, y) == kColumns, "scrolled a row, the top-left tile is the next row's");
        // The last row, partly filled.
        EmotePicker few;
        few.list(emoteList("global", 16));
        few.show();
        tileCenter(16, x, y);
        check(few.tileAt(x, y) == -1 && few.scrollMost() == 0, "past the last emote is no tile, and 2 rows don't scroll");

        // The right stick.
        {
            using namespace EmoteStick;
            check(speed(kDeadZone, 0) == 0 && speed(-kDeadZone, 0) == 0 && speed(0.1, 500) == 0, "inside the dead zone the stick does nothing");
            check(speed(1, 0) == kMaxPx && speed(-1, 0) == -kMaxPx, "all the way over is kMaxPx a frame, up positive");
            double half = speed(0.6, 0);
            check(half > 0 && std::abs(half - kMaxPx * std::pow(0.5, kCurve)) < 1e-9, "halfway past the dead zone follows the curve");
            check(speed(0.3, 0) < speed(0.6, 0) && speed(0.6, 0) < speed(0.9, 0), "further over is faster");
            check(speed(1, kRampAfterFrames) == kMaxPx && speed(1, kRampAfterFrames + kRampFrames / 2) == kMaxPx * (1 + (kRampMost - 1) / 2)
                    && speed(1, kRampAfterFrames + kRampFrames * 10) == kMaxPx * kRampMost,
                "held all the way over it ramps to kRampMost times after kRampAfterFrames");
            check(speed(1.5, 0) == kMaxPx, "a reading past 1 counts as 1");
        }
        {
            EmotePicker grid;
            grid.list(emoteList("global", 100));
            grid.show();
            check(!grid.stick(0.1, 1) && grid.offset() == 0, "a stick in the dead zone leaves the grid");
            check(grid.stick(-1, 1) && grid.offset() == EmoteStick::kMaxPx, "down on the stick scrolls toward the last row, a drag's pixels");
            check(!grid.stick(1, 0) && grid.offset() == EmoteStick::kMaxPx, "no time passed, no scroll");
            check(grid.stick(1, 1) && grid.offset() == 0, "up scrolls back");
            check(!grid.stick(1, 1) && grid.offset() == 0, "and stops at the first row");
            double before = grid.offset();
            for (int frame = 0; frame < 200; ++frame)
                grid.stick(-1, 1);
            check(grid.offset() == grid.scrollMost() && grid.offset() > before, "held down it reaches the last row and stops");
            double frames = 0;
            EmotePicker ramp;
            ramp.list(emoteList("global", 1000));
            ramp.show();
            for (; frames < EmoteStick::kRampAfterFrames + EmoteStick::kRampFrames + 10; ++frames)
                ramp.stick(-1, 1);
            double fast = ramp.offset();
            ramp.stick(-1, 1);
            check(ramp.offset() - fast == EmoteStick::kMaxPx * EmoteStick::kRampMost, "after the ramp a frame scrolls kRampMost times as far");
            ramp.stick(0, 1);
            fast = ramp.offset();
            ramp.stick(-1, 1);
            check(ramp.offset() - fast == EmoteStick::kMaxPx, "let go, the ramp starts over");
            int x, y;
            tileCenter(0, x, y);
            ramp.touchDown(x, y);
            fast = ramp.offset();
            check(!ramp.stick(-1, 1) && ramp.offset() == fast, "a finger on the grid wins over the stick");
            ramp.touchUp();
        }

        check(picker.touchDown(kTabs[1].x + 5, kTabs[1].y + 5) == Touch::Changed && picker.tab() == Tab::Channel && picker.offset() == 0,
            "a tab tap switches tabs and goes to the top");
        check(picker.touchDown(kTabs[1].x + 5, kTabs[1].y + 5) == Touch::Nothing, "tapping the shown tab does nothing");
        check(picker.touchDown(kAbc.x + 5, kAbc.y + 5) == Touch::Close, "ABC closes the grid");
        picker.list(emoteList("channel", 5));
        picker.show();
        check(picker.tab() == Tab::Channel, "with a Channel list and no Recent the grid opens on Channel");
        picker.channelLeft();
        check(!picker.arrived(Tab::Channel) && picker.shown().empty(), "another channel waits for its own list");
    }

    // The paste rules.
    {
        check(emotePaste("", "Kappa") == "Kappa ", "into an empty message, the name and a space");
        check(emotePaste("hi", "Kappa") == " Kappa ", "after text, a space first");
        check(emotePaste("hi ", "Kappa") == "Kappa ", "after a space, no second one");
        std::string full(494, 'a');
        check(emotePaste(full, "Kappa").empty(), "494 + 7 is past 500: refused");
        check(emotePaste(std::string(493, 'a'), "Kappa") == " Kappa ", "493 + 7 is exactly 500: fits");
        std::string wide;
        for (int n = 0; n < 494; ++n)
            wide += "\xc3\xa9";
        check(wide.size() == 988 && emotePaste(wide, "Kappa").empty(), "the limit counts code points, not bytes");
        check(emotePaste(std::string(480, 'a') + " ", "Kappa") == "Kappa ", "a long message with room still takes it");
    }

    // The grid inside the compose screen.
    {
        GamePadChat chat(true);
        chat.start(true);
        chat.emotes(emoteList("global", 30));
        chat.pressA(true);
        chat.typed("hello");
        Do did = chat.tap(ChatLayout::kEmotes.x + 5, ChatLayout::kEmotes.y + 5, true);
        check(did == Do::Nothing && chat.grid(), "the emotes button opens the grid");
        int x, y;
        tileCenter(2, x, y);
        chat.tap(x, y, true);
        uint32_t recentBefore = chat.recentChanges();
        did = chat.lift();
        check(did == Do::Paste && chat.paste() == " global2 " && !chat.grid(), "a tile tap pastes ' name ' and goes back to the text");
        check(chat.picker().recent().list().size() == 1 && chat.picker().recent().list()[0].id == "1002" && chat.recentChanges() != recentBefore,
            "and puts it in Recent");
        check(chat.draft() == "hello global2 ", "the draft has it before the keys hand it back");
        chat.pressMinus();
        check(chat.grid() && chat.picker().tab() == Tab::Global, "Minus opens the grid again on the tab it showed");
        chat.pressMinus();
        check(!chat.grid(), "Minus again goes back to the text");
        chat.pressMinus();
        chat.tap(kAbc.x + 5, kAbc.y + 5, true);
        check(!chat.grid() && chat.mode() == GamePadChat::Mode::Compose, "ABC goes back to the text, keys still up");
        chat.typed(std::string(495, 'a'));
        chat.pressMinus();
        chat.tap(kTabs[2].x + 5, kTabs[2].y + 5, true);
        tileCenter(0, x, y);
        chat.tap(x, y, true);
        did = chat.lift();
        check(did == Do::Nothing && chat.grid() && chat.tooLong(), "a pick that doesn't fit stays in the grid and says so");
        chat.tap(kTabs[0].x + 5, kTabs[0].y + 5, true);
        check(!chat.tooLong(), "the next touch clears it");
        chat.closed(false);
        check(!chat.grid() && chat.mode() == GamePadChat::Mode::Chat, "the keys closing takes the grid down");
        chat.pressMinus();
        check(!chat.grid(), "Minus does nothing in the chat view");
        chat.pressA(true);
        chat.pressMinus();
        check(chat.grid() && chat.picker().tab() == Tab::Recent, "the next time the keys come up it opens on Recent, which has one now");
        chat.closed(false);
        chat.update(R"({"channel":"A","login":"a","game":"","tags":[],"viewers":1,"live":true})");
        chat.emotes(emoteList("channel", 4));
        chat.update(R"({"channel":"B","login":"b","game":"","tags":[],"viewers":1,"live":true})");
        check(!chat.picker().arrived(Tab::Channel), "a channel change drops the old channel's emotes");
        chat.emotes(emoteList("channel", 4));
        chat.pageLoading();
        chat.update(R"({"channel":"C","login":"c","game":"","tags":[],"viewers":1,"live":true})");
        check(!chat.picker().arrived(Tab::Channel), "a page load drops the last channel's emotes too");
        check(!chat.emotes("{\"list\":\"global\""), "a list that doesn't read is refused");
    }

    // Recent's file.
    {
        EmoteRecent recent;
        for (int n = 0; n < 30; ++n)
            recent.add(std::to_string(n), "E" + std::to_string(n));
        check(recent.list().size() == EmoteRecent::kMost && recent.list()[0].id == "29" && recent.list().back().id == "6", "24 at most, newest first");
        recent.add("10", "E10");
        check(recent.list()[0].id == "10" && recent.list().size() == 24, "a repeat moves to the front, once");
        EmoteRecent back;
        back.read(recent.text());
        check(back.text() == recent.text(), "the file reads back the same");
        back.read("1\tKappa\r\nno tab\n2\tLUL\n1\tKappa\n\t\n3\tbad\x01name\n" + std::string(70, '9') + "\tLong\n4\tPog");
        check(back.list().size() == 3 && back.list()[0].name == "Kappa" && back.list()[1].name == "LUL" && back.list()[2].name == "Pog",
            "bad, repeated and too long lines are skipped, CRLF and no final newline read");
        std::string many;
        for (int n = 0; n < 100; ++n)
            many += std::to_string(n) + "\tE\n";
        back.read(many);
        check(back.list().size() == EmoteRecent::kMost, "a long file reads only 24");
        // An id names a file on the card and sits in a URL, so a path or a query isn't one.
        back.read("../../x\tUp\na/b\tSlash\nx.y\tDot\nz?q=1\tQuery\nemotesv2_ab12\tGood\n25\tKappa\n");
        check(back.list().size() == 2 && back.list()[0].id == "emotesv2_ab12" && back.list()[1].id == "25",
            "a file line whose id has a slash, dot or query is skipped");
        EmoteRecent paths;
        paths.add("../x", "Up");
        paths.add("a b", "Space");
        check(paths.list().empty(), "an id that isn't plain doesn't go into Recent");
        check(emoteIdOk("emotesv2_0123abcd") && emoteIdOk("25") && !emoteIdOk("") && !emoteIdOk("a/b") && !emoteIdOk("..") && !emoteIdOk(std::string(65, 'a')),
            "emoteIdOk takes letters, digits and _ up to 64");
    }

    // The LRU, by bytes for tiles and by count for card files.
    {
        SizedLru<int> tiles(4 * 1024 * 1024);
        size_t tile = 56 * 56 * 4;
        std::vector<std::string> dropped;
        for (int n = 0; n < 400; ++n) {
            auto gone = tiles.put("t" + std::to_string(n), n, tile);
            dropped.insert(dropped.end(), gone.begin(), gone.end());
            // t0 is drawn every frame.
            tiles.find("t0");
        }
        check(tiles.size() <= 4 * 1024 * 1024 && tiles.count() == (4 * 1024 * 1024) / tile, "4 MB of 56x56 tiles is 334 of them");
        check(tiles.has("t0") && !tiles.has("t1") && dropped[0] == "t1", "a tile found stays, the least recent goes first");
        check(tiles.put("big", 0, 5 * 1024 * 1024).size() == 1 && !tiles.has("big"), "one bigger than the cap isn't kept");
        size_t before = tiles.size();
        tiles.put("t399", 1, tile);
        check(tiles.size() == before && *tiles.find("t399") == 1, "putting a key again replaces it");
        SizedLru<char> files(500);
        size_t gone = 0;
        for (int n = 0; n < 650; ++n)
            gone += files.put(std::to_string(n), 0, 1).size();
        check(files.count() == 500 && gone == 150 && files.has("649") && !files.has("149") && files.has("150"), "500 files at most, oldest go");
    }

    // The fetch queue.
    {
        EmoteFetchQueue queue;
        for (int n = 0; n < 10; ++n)
            queue.want(std::to_string(n));
        check(!queue.want("3"), "asking again for a waiting one adds nothing");
        std::vector<std::string> started;
        std::string id;
        while (queue.next(0, id))
            started.push_back(id);
        check(started.size() == 6 && queue.inFlight() == 6, "6 in flight at most");
        check(started[0] == "3" && started[1] == "9", "newest asked first, and asked again counts as new");
        check(!queue.want("3"), "one in flight isn't asked again");
        queue.finished("3", Result::Done, 0);
        check(!queue.want("3") && queue.next(0, id) && queue.inFlight() == 6, "done stays done, and its slot goes to the next");
        queue.finished("9", Result::TryAgain, 100);
        queue.finished("8", Result::GiveUp, 100);
        check(queue.gaveUp("8") && !queue.want("8"), "a give up isn't asked again");
        // Drain everything else, then the retry waits its 2 s.
        std::vector<std::string> rest;
        for (int round = 0; round < 20; ++round) {
            while (queue.next(1000, id)) {
                rest.push_back(id);
                if (id != "9")
                    queue.finished(id, Result::Done, 1000);
            }
        }
        check(std::find(rest.begin(), rest.end(), "9") == rest.end(), "a try again waits");
        check(queue.next(2100, id) && id == "9", "and goes again after 2 s");
        queue.finished("9", Result::TryAgain, 2100);
        check(!queue.next(9000, id) && queue.next(10100, id) && id == "9", "the third try waits 8 s");
        queue.finished("9", Result::TryAgain, 10100);
        check(queue.gaveUp("9") && !queue.waiting(), "after 3 tries it gives up");
        check(!queue.want("9", 10200) && !queue.want("9", 10100 + EmoteFetchQueue::kCoolMs - 1), "and isn't asked for again while it cools");
        check(queue.want("9", 10100 + EmoteFetchQueue::kCoolMs) && queue.waiting() == 1, "but is once the cooling is over, with three tries again");
        check(queue.next(10100 + EmoteFetchQueue::kCoolMs, id) && id == "9", "the new ask starts at once");
        queue.finished("9", Result::GiveUp, 71000);
        check(!queue.want("9", 1e9), "a 404 stays given up for good");
        queue.forget("3");
        check(queue.want("3"), "a tile dropped from memory can be asked again");
        EmoteFetchQueue crowded;
        for (int n = 0; n < 400; ++n)
            crowded.want("c" + std::to_string(n));
        check(crowded.waiting() == EmoteFetchQueue::kMostWaiting && crowded.next(0, id) && id == "c399", "300 wait at most, the oldest asked forgotten");
        check(fetchResult(0, false) == Result::TryAgain && fetchResult(503, false) == Result::TryAgain && fetchResult(429, false) == Result::TryAgain
                && fetchResult(404, false) == Result::GiveUp && fetchResult(200, false) == Result::GiveUp && fetchResult(200, true) == Result::Done,
            "no answer, 429 and 5xx try again; 404 and a bad picture don't");
    }

    // PNGs.
    std::vector<uint8_t> good = makePng(56, 56);
    {
        EmoteTile tile;
        std::string why;
        check(good.size() > 8 && decodeEmotePng(good.data(), good.size(), tile, why) && tile.width == 56 && tile.height == 56,
            "a 56x56 PNG decodes");
        check(tile.pixels[1] == 0xffc86432u && tile.pixels[0] == 0x80643219u, "to premultiplied ARGB");
        check(tile.bytes() == 56 * 56 * 4, "12.5 KB a tile");
        using Pixels = std::vector<uint32_t>;
        std::vector<uint8_t> palette = makeRawPng(PNG_COLOR_TYPE_PALETTE, 2, { 0x1b }, { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 9, 8, 7 } }, { 0, 255 });
        check(decodeEmotePng(palette.data(), palette.size(), tile, why) && tile.pixels == Pixels { 0, 0xff00ff00, 0xff0000ff, 0xff090807 },
            "a palette PNG decodes with its see-through color");
        std::vector<uint8_t> gray = makeRawPng(PNG_COLOR_TYPE_GRAY, 2, { 0x1b });
        check(decodeEmotePng(gray.data(), gray.size(), tile, why) && tile.pixels == Pixels { 0xff000000, 0xff555555, 0xffaaaaaa, 0xffffffff },
            "a 2 bit gray PNG comes out as gray RGB");
        std::vector<uint8_t> rgb = makeRawPng(PNG_COLOR_TYPE_RGB, 8, { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 });
        check(decodeEmotePng(rgb.data(), rgb.size(), tile, why) && tile.pixels == Pixels { 0xff010203, 0xff040506, 0xff070809, 0xff0a0b0c },
            "a PNG with no alpha comes out opaque");
        std::vector<uint8_t> deep = makeRawPng(PNG_COLOR_TYPE_GRAY_ALPHA, 16, { 255, 0, 255, 0, 255, 0, 0, 0, 0, 0, 255, 0, 128, 0, 255, 0 });
        check(decodeEmotePng(deep.data(), deep.size(), tile, why) && tile.pixels == Pixels { 0xffffffff, 0, 0xff000000, 0xff808080 },
            "a 16 bit gray PNG with alpha decodes");
        std::vector<uint8_t> big = makePng(200, 200);
        check(!decodeEmotePng(big.data(), big.size(), tile, why) && tile.pixels.empty(), "200x200 is refused");
        printf("     (%s)\n", why.c_str());
        std::vector<uint8_t> cut(good.begin(), good.begin() + good.size() / 2);
        check(!decodeEmotePng(cut.data(), cut.size(), tile, why), "a PNG cut in half is refused");
        printf("     (%s)\n", why.c_str());
        std::vector<uint8_t> flipped = good;
        for (size_t i = 40; i < flipped.size() - 20; i += 7)
            flipped[i] ^= 0x5a;
        check(!decodeEmotePng(flipped.data(), flipped.size(), tile, why), "a PNG with bytes flipped is refused");
        printf("     (%s)\n", why.c_str());
        std::vector<uint8_t> huge = good;
        huge.resize(kEmotePngMostBytes + 1);
        check(!decodeEmotePng(huge.data(), huge.size(), tile, why) && why == "over 64 KB", "past 64 KB is refused before decoding");
        const char gif[] = "GIF89a....";
        check(!decodeEmotePng(reinterpret_cast<const uint8_t*>(gif), sizeof(gif), tile, why) && why == "not a PNG", "a GIF is not a PNG");
        check(!decodeEmotePng(nullptr, 0, tile, why), "nothing is not a PNG");
        // A header that claims 1x100000: refused by the limits before any row.
        std::vector<uint8_t> tall = makePng(1, 1);
        tall[20] = 0x00, tall[21] = 0x01, tall[22] = 0x86, tall[23] = 0xa0;
        check(!decodeEmotePng(tall.data(), tall.size(), tile, why), "a header that claims 100000 rows is refused");
    }

    // JPEGs, for channel pictures.
    {
        EmoteTile tile;
        std::string why;
        std::vector<uint8_t> jpeg = makeJpeg(70, 70);
        check(decodeEmoteJpeg(jpeg.data(), jpeg.size(), tile, why) && tile.width == 70 && tile.height == 70, "a 70x70 JPEG decodes");
        check(near(tile.pixels[10 * 70 + 5], 0xffdc1414u) && near(tile.pixels[10 * 70 + 65], 0xff1414dcu), "to opaque ARGB, red left and blue right");
        EmoteTile viaPicture;
        check(decodePicture(jpeg.data(), jpeg.size(), viaPicture, why) && viaPicture.pixels == tile.pixels, "decodePicture tells a JPEG by its bytes");
        check(decodePicture(good.data(), good.size(), viaPicture, why) && viaPicture.width == 56, "and a PNG");
        std::vector<uint8_t> gray = makeJpeg(50, 50, true);
        check(decodeEmoteJpeg(gray.data(), gray.size(), tile, why) && near(tile.pixels[0], 0xff808080u), "a gray JPEG comes out as gray RGB");
        std::vector<uint8_t> progressive = makeJpeg(70, 70, false, true);
        check(decodeEmoteJpeg(progressive.data(), progressive.size(), tile, why) && near(tile.pixels[65], 0xff1414dcu), "a progressive JPEG decodes");
        std::vector<uint8_t> big = makeJpeg(300, 300);
        check(!decodeEmoteJpeg(big.data(), big.size(), tile, why) && tile.pixels.empty(), "300x300 is refused before decoding");
        printf("     (%s)\n", why.c_str());
        std::vector<uint8_t> cut(jpeg.begin(), jpeg.begin() + 40);
        check(!decodeEmoteJpeg(cut.data(), cut.size(), tile, why) && tile.pixels.empty(), "a JPEG cut short is refused");
        printf("     (%s)\n", why.c_str());
        check(!decodeEmoteJpeg(good.data(), good.size(), tile, why) && why == "not a JPEG", "a PNG is not a JPEG");
        std::vector<uint8_t> huge = jpeg;
        huge.resize(kEmotePngMostBytes + 1);
        check(!decodeEmoteJpeg(huge.data(), huge.size(), tile, why) && why == "over 64 KB", "past 64 KB is refused");
        check(!decodePicture(nullptr, 0, tile, why), "nothing is no picture");
    }

    // Channel pictures' keys and URLs.
    {
        const std::string url = "https://static-cdn.jtvnw.net/jtv_user_pictures/abc-profile_image-70x70.jpeg";
        std::string key = avatarKey("lantern_Light9", url);
        check(key.compare(0, 22, "avatar_lantern_Light9_") == 0 && key.size() == 22 + 8, "a key is avatar_, the login and the URL's hash");
        check(avatarKey("lantern_light9", url + "x") != avatarKey("lantern_light9", url), "a new picture gets a new key");
        check(avatarKey("../a b/c", url).compare(0, 11, "avatar_abc_") == 0, "only letters, digits and underscores of the login go in");
        check(avatarKey(std::string(200, 'a'), url).size() == 7 + 33 + 9, "a long login is cut");
        check(pictureURLOk(url), "Twitch's picture CDN is fine");
        check(!pictureURLOk("http://static-cdn.jtvnw.net/a.png") && !pictureURLOk("https://example.com/a.png") && !pictureURLOk("https://static-cdn.jtvnw.net/")
                && !pictureURLOk("https://static-cdn.jtvnw.net/a b.png") && !pictureURLOk("") && !pictureURLOk("https://static-cdn.jtvnw.net/" + std::string(250, 'a')),
            "anything else isn't fetched");
    }

    // One picture's trip, with a fake card and network.
    {
        FakeNetwork network;
        network.good = good;
        FakeCard card;
        std::atomic<bool> stop { false };
        EmoteLoad load = loadEmote("25", network, card, stop);
        check(load.result == Result::Done && !load.fromCard && load.wrote && card.files.count("25") && network.asked.size() == 1,
            "a new picture comes from the CDN and goes on the card");
        check(emoteImageURL("25") == "https://static-cdn.jtvnw.net/emoticons/v2/25/static/dark/2.0", "the static dark 2.0 URL");
        load = loadEmote("25", network, card, stop);
        check(load.result == Result::Done && load.fromCard && network.asked.size() == 1, "the second time it comes from the card");
        card.files["26"] = { 1, 2, 3 };
        load = loadEmote("26", network, card, stop);
        check(load.result == Result::Done && !load.fromCard && card.files["26"] == good, "a broken card copy is fetched again and replaced");
        network.script["27"] = { 404 };
        load = loadEmote("27", network, card, stop);
        check(load.result == Result::GiveUp && !card.files.count("27") && load.why == "HTTP 404", "a 404 gives up with nothing on the card");
        network.bodies["28"] = { 0x89, 'P', 'N', 'G', 1, 2, 3, 4, 5 };
        load = loadEmote("28", network, card, stop);
        check(load.result == Result::GiveUp && !card.files.count("28"), "a CDN answer that doesn't decode isn't kept");
        network.script["29"] = { 0 };
        load = loadEmote("29", network, card, stop);
        check(load.result == Result::TryAgain && load.why == "couldn't connect", "no answer tries again");
        network.bodies["30"] = std::vector<uint8_t>(good.begin(), good.begin() + good.size() / 2);
        network.errors["30"] = "stalled";
        load = loadEmote("30", network, card, stop);
        check(load.result == Result::TryAgain && !card.files.count("30") && load.why == "stalled", "a 200 cut short tries again");

        const std::string url = "https://static-cdn.jtvnw.net/jtv_user_pictures/abc-profile_image-70x70.jpeg";
        std::string key = avatarKey("lanternlight", url);
        network.bodies[url] = makeJpeg(70, 70);
        load = loadPicture(key, url, network, card, stop);
        check(load.result == Result::Done && load.tile.width == 70 && card.files[key] == network.bodies[url] && network.asked.back() == url,
            "a channel's JPEG comes from its own URL and goes on the card under its key");
        size_t asked = network.asked.size();
        load = loadPicture(key, url, network, card, stop);
        check(load.result == Result::Done && load.fromCard && network.asked.size() == asked, "and the second time it comes from the card");

        int reads = card.reads;
        asked = network.asked.size();
        load = loadEmote("31", network, card, stop, false);
        check(load.result == Result::Done && !load.fromCard && load.wrote && card.reads == reads && network.asked.size() == asked + 1,
            "a picture the card's listing doesn't have skips the card and comes from the CDN");
        load = loadEmote("31", network, card, stop);
        check(load.result == Result::Done && load.fromCard && card.reads == reads + 1, "once it's on the card it's read from there");
        check(load.fetchedBytes == 0, "a picture from the card counts no fetched bytes");
        card.takes = false;
        load = loadEmote("32", network, card, stop);
        check(load.result == Result::Done && !load.wrote && load.wroteBytes == 0 && load.fetchedBytes == good.size() && !card.files.count("32"),
            "a picture the card won't take still counts its fetched bytes, for the warm-up's limit");
        card.takes = true;
    }

    // The queue and the trip together, as four fetch threads would run them, on a flaky network:
    // every picture ends done or given up, never more than 4 out at once.
    {
        FakeNetwork network;
        network.good = good;
        FakeCard card;
        std::atomic<bool> stop { false };
        EmoteFetchQueue queue;
        for (int n = 0; n < 60; ++n) {
            std::string id = std::to_string(5000 + n);
            if (n % 5 == 1)
                network.script[id] = { 503 };
            if (n % 5 == 2)
                network.script[id] = { 0, 0, 0 };
            if (n % 5 == 3)
                network.script[id] = { 404 };
            queue.want(id);
        }
        double now = 0;
        size_t most = 0;
        std::set<std::string> done;
        std::vector<std::string> out;
        for (int step = 0; step < 400 && (queue.waiting() || queue.inFlight()); ++step) {
            std::string id;
            while (queue.next(now, id))
                out.push_back(id);
            most = std::max(most, queue.inFlight());
            // One finishes each step, oldest first, as a thread would.
            if (!out.empty()) {
                std::string first = out.front();
                out.erase(out.begin());
                EmoteLoad load = loadEmote(first, network, card, stop);
                queue.finished(first, load.result, now);
                if (load.result == Result::Done)
                    done.insert(first);
            }
            now += 250;
        }
        size_t gaveUp = 0;
        for (int n = 0; n < 60; ++n)
            gaveUp += queue.gaveUp(std::to_string(5000 + n));
        check(most == 6, "6 in flight at most");
        check(done.size() == 36 && gaveUp == 24 && !queue.waiting() && !queue.inFlight(), "36 done (one 503 retried), 24 given up (no answer 3 times, 404)");
        check(card.files.size() == 36, "every done picture is on the card");
    }

    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
