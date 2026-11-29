// The GamePad's chat screen drawn on the Mac with made-up chat, to compare by eye with the mockups:
// chat.png (the chat view), notice.png (a refusal's text above the Send bar), compose.png (with a gray stand-in where swkbd's keys go), empty.png
// (no lines, no channel yet), compose-empty.png (composing with nothing typed), long.png (long names, tags and a draft past two rows), hard.png
// (long words, emoji, combining marks, CJK and right-to-left text, a deletion), scrolled.png
// (dragged up with the "New messages" pill and the scroll bar), chat.png and compose.png with the channel's picture and
// long.png with one that hasn't come yet, and the emote grid: grid.png (Global, some pictures
// in, the rest still chips), grid-scrolled.png, grid-recent.png, grid-empty-recent.png,
// grid-unavailable.png (the page's list failed) and grid-too-long.png, and the chat view with the
// stream's video in its slot the way the GamePad's frame stacks them: video.png (a 1280x720 picture),
// video-4x3.png (a 960x720 one, letterboxed), long-video.png, and composing with it:
// compose-video.png and grid-video.png. The pictures are drawn
// here, written as PNGs and read back through EmotePng, since the Mac fetches nothing. Then it times laying out and drawing 200 lines and
// prints what a full ring of the longest messages holds.
//
// With a logo given, every chat or compose or grid screen is drawn twice, without the TwitchU logo
// and with it, and the difference is checked: it has to be one block of pixels, the logo, which
// sits where ChatLogo.h puts it, with nothing but background under it in the screens that
// have text around it, and centered in the slot in the chat view. The logo's rectangle for each is
// printed as "logo NAME: x,y WxH".
//
//   chat-render DIR [LOGO.png]

#include "ChatLogo.h"
#include "ChatScreen.h"
#include "EmotePng.h"

#include <cairo.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace TwitchTV;

namespace {

// Ids with a picture "in"; the rest draw as chips, as they do while their fetch is out.
std::map<std::string, cairo_surface_t*> pictures;

cairo_status_t collect(void* closure, const unsigned char* data, unsigned int length)
{
    static_cast<std::vector<uint8_t>*>(closure)->insert(static_cast<std::vector<uint8_t>*>(closure)->end(), data, data + length);
    return CAIRO_STATUS_SUCCESS;
}

// A 56x56 face in a color from n, through PNG bytes and decodeEmotePng, as a fetched one goes.
cairo_surface_t* makePicture(int n)
{
    static const uint32_t colors[] = { 0xf2c94c, 0x9146ff, 0x2fb67c, 0xe9573f, 0x4a90e2, 0xd96cd9 };
    uint32_t rgb = colors[n % 6];
    cairo_surface_t* drawn = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 56, 56);
    cairo_t* cr = cairo_create(drawn);
    cairo_set_source_rgb(cr, ((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0, (rgb & 0xff) / 255.0);
    cairo_arc(cr, 28, 28, 25, 0, 6.28319);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.1, 0.1, 0.1);
    cairo_arc(cr, 20, 23, 4, 0, 6.28319);
    cairo_arc(cr, 36, 23, 4, 0, 6.28319);
    cairo_fill(cr);
    cairo_set_line_width(cr, 3);
    cairo_arc(cr, 28, 30, 13, 0.4, 2.74);
    cairo_stroke(cr);
    cairo_destroy(cr);
    std::vector<uint8_t> png;
    cairo_surface_write_to_png_stream(drawn, collect, &png);
    cairo_surface_destroy(drawn);
    EmoteTile tile;
    std::string why;
    if (!decodeEmotePng(png.data(), png.size(), tile, why)) {
        printf("FAILED decoding a drawn picture: %s\n", why.c_str());
        return nullptr;
    }
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, tile.width, tile.height);
    cairo_surface_flush(surface);
    auto* row = cairo_image_surface_get_data(surface);
    for (int y = 0; y < tile.height; ++y, row += cairo_image_surface_get_stride(surface))
        memcpy(row, tile.pixels.data() + static_cast<size_t>(y) * tile.width, tile.width * 4);
    cairo_surface_mark_dirty(surface);
    return surface;
}

// Twitch's own global names, for a list that looks like the real one.
const char* const kGlobalNames[] = { "Kappa", "LUL", "PogChamp", "4Head", "BibleThump", "Kreygasm", "ResidentSleeper", "SeemsGood", "VoHiYo",
    "HeyGuys", "NotLikeThis", "CoolCat", "DansGame", "FailFish", "Jebaited", "KappaPride", "MingLee", "OSFrog", "PJSalt", "SMOrc",
    "SwiftRage", "TriHard", "WutFace", "BabyRage", "BloodTrail", "CoolStoryBob", "DoritosChip", "FrankerZ", "GivePLZ", "HSWP",
    "KonCha", "Kappu", "Keepo", "MrDestructoid", "NomNom", "OpieOP", "PogBones", "RaccAttack", "SSSsss", "StinkyCheese",
    "TakeNRG", "TwitchUnity", "UnSane", "VirtualHug", "BOP", "CorgiDerp", "DarkMode", "EarthDay", "GlitchCat", "HolidayCookie",
    "imGlitch", "LuvSign", "MercyWing1", "NinjaGrumpy", "PartyHat", "PopCorn", "PrideLove", "RyuChamp", "SingsNote", "StrawBeary",
    "TPFufun", "TheIlluminati", "UWot", "WholeWheat", "BegWan", "ChefFrank", "DinoDance", "FBCatch", "GoatEmotey", "HassaanChop" };

std::string globalList(size_t count)
{
    std::string json = "{\"list\":\"global\",\"emotes\":[";
    for (size_t n = 0; n < count; ++n)
        json += std::string(n ? "," : "") + "{\"id\":\"" + std::to_string(25 + n) + "\",\"name\":\""
            + kGlobalNames[n % (sizeof(kGlobalNames) / sizeof(kGlobalNames[0]))] + "\",\"set\":\"0\",\"owner\":\"\",\"type\":\"globals\"}";
    return json + "],\"reason\":\"\"}";
}

// The mockup's chat, as wiiu.chat.messages() hands it over.
const char* const kMockup = R"([
{"id":"1","login":"t0astedbagel","display":"t0astedbagel","color":"#B9A3E3","badges":[],"text":"gg","emotes":[]},
{"id":"2","login":"lemonhawk","display":"lemonhawk","color":"#9ACD32","badges":["subscriber"],"badgeUrls":["https://static-cdn.jtvnw.net/badges/v1/a/2","https://static-cdn.jtvnw.net/badges/v1/b/2"],"text":"chat clip that","emotes":[]},
{"id":"3","login":"pixelraccoon","display":"PixelRaccoon","color":"#FF69B4","badges":[],"text":"new here, hi everyone HeyGuys","emotes":[{"start":22,"end":28,"id":"30259"}],"first":true},
{"id":"4","login":"zephyr_ok","display":"zephyr_ok","color":"#1E90FF","badges":[],"text":"is the sound off for anyone else or just me","emotes":[]},
{"id":"5","login":"novapines","display":"NovaPines","color":"#00C060","badges":["moderator"],"badgeUrls":["https://static-cdn.jtvnw.net/badges/v1/c/2"],"text":"@zephyr_ok turn the stream down a notch, the music is loud","emotes":[],"reply":{"display":"zephyr_ok","text":"is the sound off for anyone else or just me"}},
{"id":"6","login":"coldbrew_cj","display":"coldbrew_cj","color":"#FF7F50","badges":["subscriber"],"text":"no way Kappa Kappa","emotes":[{"start":7,"end":11,"id":"25"},{"start":13,"end":17,"id":"25"}]},
{"id":"7","login":"saltyfern","display":"saltyfern","color":"#5F9EA0","badges":[],"text":"LUL","emotes":[{"start":0,"end":2,"id":"425618"}]},
{"id":"8","login":"ottermelon","display":"ottermelon","color":"#FF4F9A","badges":["vip"],"text":"drop rate on that item is wild","emotes":[]},
{"id":"9","login":"marbleghost","display":"marbleghost","color":"#8A7FFF","badges":[],"text":"can we get a chat vote on the next route","emotes":[]},
{"id":"10","login":"hexwitch_","display":"hexwitch_","color":"#DAA520","badges":["subscriber"],"text":"1 for left, 2 for right","emotes":[]},
{"id":"11","login":"grimlock_dan","display":"grimlock_dan","color":"#4FA3FF","badges":[],"text":"2 obviously PogChamp","emotes":[{"start":12,"end":19,"id":"305954156"}]},
{"id":"12","login":"windowseat","display":"windowseat","color":"#3CB371","badges":[],"text":"been lurking all night, this is a good one","emotes":[]},
{"id":"13","login":"lanternlight","display":"LanternLight","color":"#FF4500","badges":["broadcaster","subscriber"],"text":"WE ARE SO BACK","emotes":[]}
])";

// Hard text: no spaces, emoji sequences, piles of combining marks, CJK, Arabic and Hebrew, a /me,
// a dark color, no color, broken bytes, and a message that gets deleted.
const char* const kHard = R"([
{"id":"h1","login":"wordwall","display":"wordwall","color":"#0000FF","text":"wwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwww end"},
{"id":"h2","login":"emojifan","display":"emojifan","color":"","text":"family \ud83d\udc68\u200d\ud83d\udc69\u200d\ud83d\udc67\u200d\ud83d\udc66 thumbs \ud83d\udc4d\ud83c\udffd flag \ud83c\uddef\ud83c\uddf5 heart \u2764\ufe0f lone \ud83d"},
{"id":"h3","login":"zalgo","display":"zalgo","color":"#FFFFFF","text":"Z\u0351\u0352\u0353\u0354\u0355\u0356\u0357\u0358\u0359\u035a\u035b\u035c\u035d\u035e\u035f\u0360\u0361\u0362\u0363\u0364\u0365\u0366\u0367\u0368\u0369\u036a\u036b\u036c\u036d\u036e\u036f\u0300\u0301\u0302\u0303\u0304\u0305\u0306\u0307\u0308a\u0300\u0301\u0302l\u0303g\u0304o cafe\u0301"},
{"id":"h4","login":"tokyo","display":"\u6771\u4eac\u306e\u732b","text":"\u65e5\u672c\u8a9e\u306e\u30c1\u30e3\u30c3\u30c8\u3082\u8aad\u3081\u307e\u3059\u304b\uff1f\u4e2d\u6587\u4e5f\u53ef\u4ee5\u3002\ud55c\uad6d\uc5b4\ub3c4"},
{"id":"h5","login":"cairo","display":"cairo","color":"#D2691E","text":"\u0645\u0631\u062d\u0628\u0627 \u0628\u0627\u0644\u062c\u0645\u064a\u0639 and \u05e9\u05dc\u05d5\u05dd \u05e2\u05d5\u05dc\u05dd mixed"},
{"id":"h6","login":"waver","display":"waver","color":"#202020","text":"waves at chat","action":true},
{"id":"h7","login":"spammer","display":"spammer","color":"#00FF7F","text":"buy followers at a site I won't name"},
{"id":"h8","login":"a_very_long_login_name_xx","display":"ADisplayNameThatIsWayTooLongToFitOnTheChatScreenAtAllReallyItGoesOnAndOn","badges":["broadcaster","moderator","vip","subscriber"],"text":"name test"},
{"id":"h9","login":"broken","display":"broken","text":"tab\there and an emote at the end Kappa","emotes":[{"start":33,"end":37,"id":"25"},{"start":35,"end":36,"id":"overlap"},{"start":90,"end":99,"id":"past"}]}
])";

// A made-up stream picture, width x height: color bars, a frame around the edge and the size in the
// middle, so a crop, a stretch or a wrong place shows.
cairo_surface_t* makeFrame(int width, int height)
{
    static const uint32_t bars[] = { 0xc0c0c0, 0xc0c000, 0x00c0c0, 0x00c000, 0xc000c0, 0xc00000, 0x0000c0 };
    cairo_surface_t* frame = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t* cr = cairo_create(frame);
    for (int i = 0; i < 7; ++i) {
        uint32_t rgb = bars[i];
        cairo_set_source_rgb(cr, ((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0, (rgb & 0xff) / 255.0);
        cairo_rectangle(cr, width * i / 7.0, 0, width / 7.0 + 1, height);
        cairo_fill(cr);
    }
    cairo_set_source_rgb(cr, 0.1, 0.1, 0.12);
    cairo_rectangle(cr, width * 0.2, height * 0.3, width * 0.6, height * 0.4);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_set_line_width(cr, height / 36.0);
    cairo_rectangle(cr, height / 72.0, height / 72.0, width - height / 36.0, height - height / 36.0);
    cairo_stroke(cr);
    cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, height / 7.0);
    char text[32];
    snprintf(text, sizeof(text), "%dx%d", width, height);
    cairo_text_extents_t extents;
    cairo_text_extents(cr, text, &extents);
    cairo_move_to(cr, (width - extents.x_advance) / 2, height / 2.0 + extents.height / 2);
    cairo_show_text(cr, text);
    cairo_destroy(cr);
    return frame;
}

// A stand-in for swkbd's keys from kKeysTop down.
void drawKeys(cairo_t* cr)
{
    cairo_set_source_rgb(cr, 0.78, 0.79, 0.80);
    cairo_rectangle(cr, 0, ChatLayout::kKeysTop, ChatLayout::kWidth, ChatLayout::kHeight - ChatLayout::kKeysTop);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.3, 0.3, 0.3);
    cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 16);
    cairo_move_to(cr, 300, 360);
    cairo_show_text(cr, "swkbd's keys from y=230, OK reads Send");
}

// The GamePad's frame the way Screen draws it with the chat screen's video box set: black, the
// picture fitted inside GamePadChat::videoRect() and centered, then the chat screen's image over it
// by its alpha, and swkbd's stand-in while composing. Also checks the image leaves exactly the slot
// see-through.
bool writeVideo(const std::string& dir, const char* name, GamePadChat& chat, cairo_surface_t* frame)
{
    using namespace ChatLayout;
    const ChatRect kPreview = chat.videoRect();
    cairo_surface_t* overlay = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kWidth, kHeight);
    drawChatScreen(cairo_image_surface_get_data(overlay), cairo_image_surface_get_stride(overlay), chat, true);
    cairo_surface_mark_dirty(overlay);
    const auto* pixels = cairo_image_surface_get_data(overlay);
    int stride = cairo_image_surface_get_stride(overlay);
    int wrong = 0;
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            uint32_t alpha = reinterpret_cast<const uint32_t*>(pixels + y * stride)[x] >> 24;
            wrong += kPreview.contains(x, y) ? alpha != 0 : alpha != 0xff;
        }
    }
    printf("%s: the image is see-through in the %dx%d slot and opaque everywhere else: %s (%d pixels off)\n", name, kPreview.width, kPreview.height,
        wrong ? "WRONG" : "right", wrong);

    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kWidth, kHeight);
    cairo_t* cr = cairo_create(surface);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_paint(cr);
    double frameWidth = cairo_image_surface_get_width(frame);
    double frameHeight = cairo_image_surface_get_height(frame);
    double scale = std::min(kPreview.width / frameWidth, kPreview.height / frameHeight);
    // Within 5 percent of the box's shape it gets stretched to the box, as Screen does.
    double box = static_cast<double>(kPreview.width) / kPreview.height;
    bool snap = std::fabs(frameWidth / frameHeight / box - 1) <= 0.05;
    double scaleX = snap ? kPreview.width / frameWidth : scale;
    double scaleY = snap ? kPreview.height / frameHeight : scale;
    cairo_save(cr);
    cairo_translate(cr, kPreview.x + (kPreview.width - frameWidth * scaleX) / 2, kPreview.y + (kPreview.height - frameHeight * scaleY) / 2);
    cairo_scale(cr, scaleX, scaleY);
    cairo_set_source_surface(cr, frame, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_rectangle(cr, 0, 0, frameWidth, frameHeight);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_set_source_surface(cr, overlay, 0, 0);
    cairo_paint(cr);
    if (chat.mode() == GamePadChat::Mode::Compose)
        drawKeys(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(overlay);
    std::string path = dir + "/" + name;
    bool ok = cairo_surface_write_to_png(surface, path.c_str()) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(surface);
    printf("%s %s\n", ok ? "wrote" : "FAILED", path.c_str());
    return ok && !wrong;
}

std::string logoPath;

uint32_t pixelAt(cairo_surface_t* surface, int x, int y)
{
    return reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(surface) + y * cairo_image_surface_get_stride(surface))[x] & 0xffffff;
}

// Compares the screen without the logo to the one with it; false and a line say what's wrong.
bool checkLogo(const char* name, GamePadChat& chat, cairo_surface_t* without, cairo_surface_t* with)
{
    using namespace ChatLayout;
    int x0 = kWidth, y0 = kHeight, x1 = -1, y1 = -1;
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            if (pixelAt(without, x, y) == pixelAt(with, x, y))
                continue;
            x0 = std::min(x0, x);
            y0 = std::min(y0, y);
            x1 = std::max(x1, x);
            y1 = std::max(y1, y);
        }
    }
    if (x1 < 0) {
        printf("FAILED logo %s: the logo draws nothing\n", name);
        return false;
    }
    ChatRect box { x0, y0, x1 - x0 + 1, y1 - y0 + 1 };
    printf("logo %s: %d,%d %dx%d\n", name, box.x, box.y, box.width, box.height);
    bool ok = true;
    bool compose = chat.mode() == GamePadChat::Mode::Compose;
    if (!compose) {
        ChatRect inner { kPreview.x + ChatLogo::kPad, kPreview.y + ChatLogo::kPad, kPreview.width - 2 * ChatLogo::kPad, kPreview.height - 2 * ChatLogo::kPad };
        bool inside = box.x >= inner.x && box.y >= inner.y && box.x + box.width <= inner.x + inner.width && box.y + box.height <= inner.y + inner.height;
        int offX = (box.x - kPreview.x) - (kPreview.x + kPreview.width - box.x - box.width);
        int offY = (box.y - kPreview.y) - (kPreview.y + kPreview.height - box.y - box.height);
        if (!inside || std::abs(offX) > 1 || std::abs(offY) > 1) {
            printf("FAILED logo %s: not centered in the slot with 8 px around (off by %d,%d)\n", name, offX, offY);
            ok = false;
        }
        return ok;
    }
    // Under the logo, the screen without it has to be flat: the background, the bar's panel, or a
    // first-message row's tint.
    int text = 0;
    for (int y = box.y; y < box.y + box.height; ++y) {
        for (int x = box.x; x < box.x + box.width; ++x) {
            uint32_t p = pixelAt(without, x, y);
            text += p != 0x18181b && p != 0x1f1f23 && p != 0x2a2338;
        }
    }
    if (text) {
        printf("FAILED logo %s: %d pixels of text or art under the logo\n", name, text);
        ok = false;
    }
    return ok;
}

bool write(const std::string& dir, const char* name, GamePadChat& chat, bool keys)
{
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ChatLayout::kWidth, ChatLayout::kHeight);
    bool logoOk = true;
    if (!logoPath.empty()) {
        cairo_surface_t* without = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ChatLayout::kWidth, ChatLayout::kHeight);
        loadChatLogo(nullptr);
        drawChatScreen(cairo_image_surface_get_data(without), cairo_image_surface_get_stride(without), chat);
        cairo_surface_mark_dirty(without);
        if (!loadChatLogo(logoPath.c_str()))
            printf("FAILED the logo %s didn't load\n", logoPath.c_str());
        drawChatScreen(cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface), chat);
        cairo_surface_mark_dirty(surface);
        logoOk = checkLogo(name, chat, without, surface);
        cairo_surface_destroy(without);
    } else {
        drawChatScreen(cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface), chat);
        cairo_surface_mark_dirty(surface);
    }
    if (keys) {
        cairo_t* cr = cairo_create(surface);
        drawKeys(cr);
        cairo_destroy(cr);
    }
    std::string path = dir + "/" + name;
    bool ok = cairo_surface_write_to_png(surface, path.c_str()) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(surface);
    printf("%s %s\n", ok ? "wrote" : "FAILED", path.c_str());
    return ok && logoOk;
}

// The field's placeholder against the same words drawn here in the screen's font, size and gray
// over the field's own fill. The first 4 px are left out for the compose caret.
bool checkPlaceholder(const char* name, GamePadChat& chat, double left, double baseline, double size, const char* words)
{
    cairo_surface_t* drawn = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ChatLayout::kWidth, ChatLayout::kHeight);
    drawChatScreen(cairo_image_surface_get_data(drawn), cairo_image_surface_get_stride(drawn), chat);
    cairo_surface_mark_dirty(drawn);
    uint32_t fill = pixelAt(drawn, static_cast<int>(left) - 4, static_cast<int>(baseline) - 4);
    cairo_surface_t* hand = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ChatLayout::kWidth, ChatLayout::kHeight);
    cairo_t* cr = cairo_create(hand);
    cairo_set_source_rgb(cr, ((fill >> 16) & 0xff) / 255.0, ((fill >> 8) & 0xff) / 255.0, (fill & 0xff) / 255.0);
    cairo_paint(cr);
    cairo_select_font_face(cr, "Inter", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
    cairo_set_source_rgb(cr, 0xad / 255.0, 0xad / 255.0, 0xb8 / 255.0);
    cairo_move_to(cr, left, baseline);
    cairo_show_text(cr, words);
    cairo_destroy(cr);
    cairo_surface_flush(hand);
    auto near = [](uint32_t a, uint32_t b) {
        for (int shift = 0; shift < 24; shift += 8) {
            if (std::abs(static_cast<int>((a >> shift) & 0xff) - static_cast<int>((b >> shift) & 0xff)) > 2)
                return false;
        }
        return true;
    };
    int wrong = 0;
    for (int y = static_cast<int>(baseline - size); y < static_cast<int>(baseline) + 6; ++y) {
        for (int x = static_cast<int>(left) + 4; x < static_cast<int>(left) + 220; ++x)
            wrong += !near(pixelAt(drawn, x, y), pixelAt(hand, x, y));
    }
    cairo_surface_destroy(drawn);
    cairo_surface_destroy(hand);
    printf("%s placeholder %s: %d pixels differ from \"%s\"\n", wrong ? "FAILED" : "PASS", name, wrong, words);
    return !wrong;
}

double msSince(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// count messages as JSON, n from first, each about length characters with an emote.
std::string batch(int first, int count, size_t length)
{
    std::string json = "[";
    for (int n = first; n < first + count; ++n) {
        std::string text = "message " + std::to_string(n) + " Kappa";
        while (text.size() < length)
            text += " words go here";
        text.resize(length);
        json += std::string(n > first ? "," : "") + "{\"id\":\"m" + std::to_string(n) + "\",\"login\":\"user" + std::to_string(n % 97)
            + "\",\"display\":\"User" + std::to_string(n % 97) + "\",\"badges\":[\"subscriber\"],\"text\":\"" + text
            + "\",\"emotes\":[{\"start\":" + std::to_string(9 + std::to_string(n).size()) + ",\"end\":" + std::to_string(13 + std::to_string(n).size())
            + ",\"id\":\"25\"}]}";
    }
    return json + "]";
}

bool near(uint32_t rgb, uint32_t want, int slack)
{
    for (int shift = 0; shift <= 16; shift += 8) {
        if (std::abs(static_cast<int>((rgb >> shift) & 0xff) - static_cast<int>((want >> shift) & 0xff)) > slack)
            return false;
    }
    return true;
}

// Draws the channel block live and offline: the live one has the ring on the picture's edge and the red pill
// on its bottom, the offline one has neither. live.png and offline.png show both.
bool writeLiveRing(const std::string& dir, const char* avatar)
{
    using namespace ChatLayout;
    bool ok = true;
    for (bool live : { true, false }) {
        GamePadChat chat(true, true);
        chat.start(true);
        chat.update(std::string(R"({"channel":"LanternLight","login":"lanternlight","game":"Hollow Lantern","title":"Hollow Lantern any%","tags":[],"viewers":42597,"uptime":5025,"live":)")
            + (live ? "true" : "false") + R"(,"avatar":")" + avatar + "\"}");
        ok &= write(dir, live ? "live.png" : "offline.png", chat, false);
        cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kWidth, kHeight);
        drawChatScreen(cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface), chat);
        cairo_surface_flush(surface);
        int centerX = kAvatar.x + kAvatar.width / 2;
        uint32_t ring = pixelAt(surface, centerX, kAvatar.y + 1);
        uint32_t pill = pixelAt(surface, centerX - 12, kAvatar.y + kAvatar.height - 8 + 3);
        bool ringed = near(ring, 0xf78f55, 24);
        bool red = near(pill, 0xe91916, 8);
        bool wrong = live ? !(ringed && red) : (ringed || red);
        if (wrong)
            printf("FAILED live ring %s: ring %06x pill %06x\n", live ? "live" : "offline", ring, pill);
        ok &= !wrong;
        cairo_surface_destroy(surface);
    }
    return ok;
}

// The header in both placements, including a subline with no metadata left of the icon.
bool writeShareHeader(const std::string& dir)
{
    using namespace ChatLayout;
    bool ok = true;
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kWidth, kHeight);
    cairo_t* cr = cairo_create(surface);
    cairo_select_font_face(cr, "Inter", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    double ascents[2];
    int index = 0;
    for (int size : { 20, 14 }) {
        cairo_set_font_size(cr, size);
        cairo_text_extents_t ink;
        cairo_font_extents_t font;
        cairo_text_extents(cr, "Hk", &ink);
        cairo_font_extents(cr, &font);
        ascents[index++] = -ink.y_bearing;
        double baseline = size == 20 ? kNameBaseline : kSubBaseline;
        double height = size == 20 ? 20 : 16;
        printf("share metrics: %d px, font ascent %.2f descent %.2f, Hk ink ascent %.2f, baseline %.2f, icon top %.2f center %.2f\n",
            size, font.ascent, font.descent, -ink.y_bearing, baseline,
            baseline + ink.y_bearing / 2 - height / 2, baseline + ink.y_bearing / 2);
    }
    for (bool wide : { false, true }) {
        for (bool live : { false, true }) {
            for (bool counts : { false, true }) {
                GamePadChat chat(true, true);
                chat.start(true);
                std::string name = wide ? std::string(25, 'W') : "LanternLight";
                chat.update("{\"channel\":\"" + name + "\",\"login\":\"x\",\"title\":\"A stream title\",\"game\":\""
                    + (counts ? "A Game Whose Name Is Far Too Long To Fit Beside Time And Viewers" : "")
                    + "\",\"uptime\":5025,\"live\":" + (live ? "true" : "false") + ",\"viewers\":" + (counts ? "35901" : "-1") + "}");
                drawChatScreen(cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface), chat);
                auto h = chat.header();
                cairo_set_font_size(cr, 20);
                cairo_text_extents_t ink;
                cairo_text_extents(cr, name.c_str(), &ink);
                double width = ink.x_advance;
                bool placement = h.shareOnName == !wide && h.shareX >= kInfoLeft
                    && h.shareX + h.shareWidth <= kInfoRight + 0.001
                    && std::fabs(h.shareY + h.shareHeight / 2 - (h.shareOnName ? kNameBaseline - ascents[0] / 2 : kSubBaseline - ascents[1] / 2)) < 0.001;
                printf("%s share header: %s, live %d, viewers %d, name advance %.2f, icon %.2f,%.2f %.2fx%.2f, touch %d,%d %dx%d\n",
                    placement ? "PASS" : "FAIL", wide ? "25 W" : "short", live, counts, width,
                    h.shareX, h.shareY, h.shareWidth, h.shareHeight,
                    h.shareTouch.x, h.shareTouch.y, h.shareTouch.width, h.shareTouch.height);
                ok &= placement;
                std::string file = std::string("share-") + (wide ? "wide" : "short") + (live ? "-live" : "-offline") + (counts ? "-viewers.png" : "-unknown.png");
                ok &= write(dir, file.c_str(), chat, false);
            }
        }
    }
    GamePadChat disabled(true, false);
    disabled.start(true);
    disabled.update(R"({"channel":"LanternLight","login":"lanternlight","live":true})");
    drawChatScreen(cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface), disabled);
    auto hidden = disabled.header();
    bool absent = hidden.shareWidth == 0 && hidden.shareHeight == 0
        && hidden.shareTouch.width == 0 && hidden.shareTouch.height == 0;
    // The enabled icon's pixels are background with the bridge off.
    cairo_set_font_size(cr, 20);
    cairo_text_extents_t nameInk;
    cairo_text_extents(cr, "LanternLight", &nameInk);
    auto enabled = header(nameInk.x_advance, nameInk.x_bearing + nameInk.width, 0, 0, 0, 0, ascents[0], ascents[1]);
    for (int y = static_cast<int>(std::floor(enabled.shareY)); y < std::ceil(enabled.shareY + enabled.shareHeight); ++y) {
        for (int x = static_cast<int>(std::floor(enabled.shareX)); x < std::ceil(enabled.shareX + enabled.shareWidth); ++x)
            absent &= near(pixelAt(surface, x, y), 0x18181b, 0);
    }
    printf("%s share header: HOMEBREW_COMMUNITY=0 draws no icon and has no touch target\n", absent ? "PASS" : "FAIL");
    ok &= absent;
    ok &= write(dir, "share-disabled.png", disabled, false);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return ok;
}

} // namespace

cairo_surface_t* EmoteImages::get(const std::string& id)
{
    auto at = pictures.find(id);
    return at == pictures.end() ? nullptr : at->second;
}

cairo_surface_t* EmoteImages::tile(const std::string& id)
{
    return get(id);
}

void EmoteImages::beginPicker() { }

void EmoteImages::endPicker() { }

cairo_surface_t* EmoteImages::picture(const std::string& key, const std::string&)
{
    return get(key);
}

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: chat-render DIR [LOGO.png]\n");
        return 2;
    }
    std::string dir = argv[1];
    if (argc == 3)
        logoPath = argv[2];
    bool ok = true;
    ok &= writeShareHeader(dir);
    ChatMeasure measure = chatMeasure();

    GamePadChat empty(true, true);
    empty.start(true);
    ok &= write(dir, "empty.png", empty, false);
    // The GamePad's own field, at rest on the Send bar and open with nothing typed.
    ok &= checkPlaceholder("Send bar", empty, ChatLayout::kSendBar.x + 16, ChatLayout::kSendBar.y + 34, 18, "Send a message");
    GamePadChat composing(true, true);
    composing.start(true);
    composing.fieldFocused(true);
    composing.settle();
    composing.pressA(true);
    ok &= composing.mode() == GamePadChat::Mode::Compose;
    ok &= write(dir, "compose-empty.png", composing, true);
    ok &= checkPlaceholder("compose", composing, ChatLayout::kComposeBox.x + 16, ChatLayout::kComposeBox.y + 35, ChatLayout::kComposeText, "Send a message");

    GamePadChat chat(true, true);
    chat.start(true);
    const char* avatar = "https://static-cdn.jtvnw.net/jtv_user_pictures/lanternlight-profile_image-70x70.png";
    pictures[avatarKey("lanternlight", avatar)] = makePicture(1);
    for (const char* badge : { "a", "b", "c" })
        pictures[avatarKey("badge", std::string("https://static-cdn.jtvnw.net/badges/v1/") + badge + "/2")] = makePicture(badge[0] - 'a' + 2);
    chat.update(std::string(R"({"channel":"LanternLight","login":"lanternlight","game":"Hollow Lantern","title":"Hollow Lantern any% with the 4 h DVR, chat picks the route","tags":[],"viewers":42597,"uptime":5025,"live":true,"avatar":")") + avatar + "\"}");
    chat.messages(kMockup, measure);
    ok &= write(dir, "chat.png", chat, false);
    ok &= writeLiveRing(dir, avatar);
    // A refusal after Send, above the Send bar.
    chat.setNotice("This room is in slow mode and you are sending messages too quickly.", measure);
    ok &= write(dir, "notice.png", chat, false);
    chat.setNotice("Your account must have a verified phone number to chat in this channel. Verify it in Settings, Security and Privacy, at twitch.tv/settings/security on a computer or phone.", measure);
    ok &= write(dir, "notice-long.png", chat, false);
    chat.setNotice("", measure);
    cairo_surface_t* frame = makeFrame(1280, 720);
    ok &= writeVideo(dir, "video.png", chat, frame);
    cairo_surface_destroy(frame);
    // A picture of another shape, an ad's for one, letterboxed in the slot.
    frame = makeFrame(960, 720);
    ok &= writeVideo(dir, "video-4x3.png", chat, frame);
    cairo_surface_destroy(frame);
    chat.pressA(true);
    chat.typed("that clutch was insane ShockedPog lets go");
    ok &= write(dir, "compose.png", chat, true);
    frame = makeFrame(1280, 720);
    ok &= writeVideo(dir, "compose-video.png", chat, frame);
    chat.pressMinus();
    ok &= writeVideo(dir, "grid-video.png", chat, frame);
    chat.pressMinus();
    cairo_surface_destroy(frame);

    GamePadChat crowded(true, true);
    crowded.start(true);
    crowded.update(R"({"channel":"AChannelWithAVeryLongDisplayNameThatGoesOnAndOn","login":"x","game":"A Game Whose Name Is Far Too Long To Fit In The Space Next To The Button","tags":["Tag One That Is Long","Two","Three"],"viewers":1,"live":false,"avatar":"https://static-cdn.jtvnw.net/not-in-yet.png"})");
    crowded.messages(R"([{"id":"l1","login":"someone_with_a_long_name","display":"someone_with_a_long_name_here","color":"#FF69B4","text":"a message long enough that it has to wrap onto a second row and then a third row and then it keeps going past the third row so it shows the hanging indent on every row after the first one"}])", measure);
    ok &= write(dir, "long.png", crowded, false);
    frame = makeFrame(1280, 720);
    ok &= writeVideo(dir, "long-video.png", crowded, frame);
    cairo_surface_destroy(frame);
    crowded.pressA(true);
    crowded.typed(std::string(200, 'w') + " and then some words after it all " + std::string(120, 'k'));
    ok &= write(dir, "long-compose.png", crowded, true);

    GamePadChat hard(true, true);
    hard.start(true);
    hard.update(R"({"channel":"HardText","login":"hardtext","game":"Unicode","tags":[],"viewers":3,"live":true})");
    hard.messages(kHard, measure);
    hard.messages(R"([{"deleted":true,"id":"","login":"spammer"}])", measure);
    ok &= write(dir, "hard.png", hard, false);

    GamePadChat scrolled(true, true);
    scrolled.start(true);
    scrolled.update(R"({"channel":"LanternLight","login":"lanternlight","game":"Hollow Lantern","tags":["English"],"viewers":42597,"live":true})");
    for (int n = 0; n < 60; n += 20)
        scrolled.messages(batch(n, 20, 60), measure);
    scrolled.frame(1000);
    scrolled.tap(400, 200, true);
    scrolled.drag(400, 400);
    scrolled.lift();
    scrolled.messages(batch(60, 7, 40), measure);
    scrolled.frame(1400);
    ok &= write(dir, "scrolled.png", scrolled, false);

    // The emote grid: two thirds of the pictures in, the rest still chips.
    for (int n = 0; n < 70; ++n) {
        if (n % 3 != 2)
            pictures[std::to_string(25 + n)] = makePicture(n);
    }
    GamePadChat grid(true, true);
    grid.start(true);
    grid.update(R"({"channel":"LanternLight","login":"lanternlight","game":"Hollow Lantern","tags":["English"],"viewers":42597,"live":true})");
    grid.emotes(globalList(70));
    grid.emotes(R"({"list":"channel","emotes":[],"reason":"http 401"})");
    grid.pressA(true);
    grid.typed("that clutch");
    grid.pressMinus();
    ok &= write(dir, "grid.png", grid, true);
    grid.tap(400, 200, true);
    grid.drag(400, 110);
    grid.lift();
    ok &= write(dir, "grid-scrolled.png", grid, true);
    grid.tap(EmoteLayout::kTabs[1].x + 4, EmoteLayout::kTabs[1].y + 4, true);
    grid.lift();
    ok &= write(dir, "grid-unavailable.png", grid, true);
    grid.tap(EmoteLayout::kTabs[0].x + 4, EmoteLayout::kTabs[0].y + 4, true);
    grid.lift();
    ok &= write(dir, "grid-empty-recent.png", grid, true);
    // Global again, Kappa picked: back to the text with it pasted.
    auto tapTile = [&grid](int index) {
        grid.tap(EmoteLayout::kLeft + (index % EmoteLayout::kColumns) * EmoteLayout::kPitch + 30,
            EmoteLayout::kTop + (index / EmoteLayout::kColumns) * EmoteLayout::kPitch + 30, true);
        grid.lift();
    };
    auto tapTab = [&grid](int tab) {
        grid.tap(EmoteLayout::kTabs[tab].x + 4, EmoteLayout::kTabs[tab].y + 4, true);
        grid.lift();
    };
    tapTab(2);
    tapTile(0);
    grid.typed(grid.draft());
    ok &= write(dir, "compose-after-pick.png", grid, true);
    // Two more from Global, which the grid reopens on, then Recent.
    grid.pressMinus();
    tapTile(1);
    grid.pressMinus();
    tapTile(16);
    grid.pressMinus();
    tapTab(0);
    ok &= write(dir, "grid-recent.png", grid, true);
    grid.typed(std::string(495, 'a'));
    tapTab(2);
    tapTile(0);
    ok &= write(dir, "grid-too-long.png", grid, true);

    // Timing: the grid drawn over and over, every tile a picture.
    for (int n = 0; n < 70; ++n) {
        if (!pictures.count(std::to_string(25 + n)))
            pictures[std::to_string(25 + n)] = makePicture(n);
    }
    grid.typed("");
    tapTab(2);
    std::vector<unsigned char> gridPixels(ChatLayout::kWidth * ChatLayout::kHeight * 4);
    auto gridStart = std::chrono::steady_clock::now();
    for (int k = 0; k < 50; ++k)
        drawChatScreen(gridPixels.data(), ChatLayout::kWidth * 4, grid);
    printf("timing: emote grid of 42 pictures drawn in %.2f ms a frame\n", msSince(gridStart) / 50);

    // Timing: 200 lines laid out as they come in, then the chat view drawn over and over.
    GamePadChat timed(true, true);
    timed.start(true);
    timed.update(R"({"channel":"LanternLight","login":"lanternlight","game":"Hollow Lantern","tags":["English"],"viewers":42597,"live":true})");
    auto start = std::chrono::steady_clock::now();
    for (int n = 0; n < 200; n += 20)
        timed.messages(batch(n, 20, 120), measure);
    double layoutMs = msSince(start);
    std::vector<unsigned char> pixels(ChatLayout::kWidth * ChatLayout::kHeight * 4);
    const int draws = 100;
    start = std::chrono::steady_clock::now();
    for (int k = 0; k < draws; ++k)
        drawChatScreen(pixels.data(), ChatLayout::kWidth * 4, timed);
    double drawMs = msSince(start) / draws;
    printf("timing: 200 lines of 120 characters laid out in %.2f ms (%.3f ms a line), chat view drawn in %.2f ms a frame\n",
        layoutMs, layoutMs / 200, drawMs);

    // The compose screen with the video beside the lines, which lays them out at its own width: the
    // first draw lays out what shows, the rest lay out nothing.
    timed.pressA(true);
    drawChatScreen(pixels.data(), ChatLayout::kWidth * 4, timed, true);
    unsigned laid = chatLayoutCount();
    start = std::chrono::steady_clock::now();
    for (int k = 0; k < draws; ++k)
        drawChatScreen(pixels.data(), ChatLayout::kWidth * 4, timed, true);
    printf("timing: compose with video drawn in %.2f ms a frame, %u layouts in %d draws\n", msSince(start) / draws, chatLayoutCount() - laid, draws);
    ok &= chatLayoutCount() == laid;
    laid = chatLayoutCount();
    drawChatScreen(pixels.data(), ChatLayout::kWidth * 4, timed, false);
    ok &= chatLayoutCount() == laid;

    // Memory: the ring full of the longest messages.
    GamePadChat full(true, true);
    full.start(true);
    start = std::chrono::steady_clock::now();
    for (int n = 0; n < 600; n += 30)
        full.messages(batch(n, 30, 500), measure);
    double fullMs = msSince(start);
    printf("memory: %zu lines of 500 characters hold %zu bytes, ring and layouts (cap 2097152); laid out at %.3f ms a line\n",
        full.log().size(), full.log().bytes(), fullMs / 600);
    ok &= full.log().bytes() <= 2097152;

    // A line with 32 emotes: the first and the 32nd arriving together still change its signature.
    ChatLine signs;
    for (int n = 0; n < 32; ++n)
        signs.emotes.push_back(ChatEmote { static_cast<uint16_t>(n), static_cast<uint16_t>(n + 1), "sig" + std::to_string(n) });
    uint32_t none = chatPictures(signs);
    pictures["sig0"] = makePicture(0);
    uint32_t first = chatPictures(signs);
    pictures["sig31"] = makePicture(1);
    uint32_t both = chatPictures(signs);
    bool signed32 = none != first && both != first && both != none;
    printf("%s pictures for emotes 0 and 31 change a line's signature\n", signed32 ? "PASS" : "FAIL");
    ok &= signed32;
    return ok ? 0 : 1;
}
