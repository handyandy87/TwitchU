// ChatScreen.h's drawing. Sizes and places come from ChatLayout in GamePadChat.h.

#include "ChatScreen.h"

#include "ChatLogo.h"
#include "ChatPressed.h"
#include "EmotePng.h"
#include "TextMeasure.h"

#include <cairo.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace TwitchTV {

namespace {

using namespace ChatLayout;

// Starshot's dark palette.
constexpr uint32_t kBackground = 0x18181b;
constexpr uint32_t kPanel = 0x1f1f23;
constexpr uint32_t kHairline = 0x2f2f35;
constexpr uint32_t kButton = 0x464649;
constexpr uint32_t kText = 0xefeff1;
constexpr uint32_t kMuted = 0xadadb8;
constexpr uint32_t kLink = 0xb9a3e3;
constexpr uint32_t kBrand = 0x6441a5;
constexpr uint32_t kLive = 0xe91916;
// The live ring around the channel picture, orange at the top to pink at the bottom.
constexpr uint32_t kRingTop = 0xf78f55;
constexpr uint32_t kRingBottom = 0xe0508f;
constexpr double kLiveRingWidth = 2.5;
constexpr double kLivePillHeight = 18;
constexpr uint32_t kPreviewFill = 0x0e0e10;

const char* const kEllipsis = "...";
// The GamePad's own field with nothing typed, on the Send bar and in compose. The TV's box has its
// own words.
const char* const kPlaceholder = "Send a message";
// Starshot's font. Where fontconfig has no Inter it hands back its default sans, which on the
// console is the system font.
const char* const kFontFamily = "Inter";

// The TwitchU logo, one small surface made once (81x92, about 30 KB). Engine thread only.
const char* const kLogoPath = "/vol/content/chat-logo.png";
cairo_surface_t* logoSurface = nullptr;
bool logoTried = false;

cairo_surface_t* logo()
{
    if (!logoTried)
        loadChatLogo(kLogoPath);
    return logoSurface;
}

// The logo in rect, scaled down from its own size by cairo's best filter, so a 1:1 draw is a copy.
void drawLogo(cairo_t* cr, const ChatRect& rect)
{
    cairo_surface_t* art = logo();
    if (!art || ChatLogo::empty(rect))
        return;
    cairo_save(cr);
    cairo_translate(cr, rect.x, rect.y);
    cairo_scale(cr, static_cast<double>(rect.width) / cairo_image_surface_get_width(art),
        static_cast<double>(rect.height) / cairo_image_surface_get_height(art));
    cairo_set_source_surface(cr, art, 0, 0);
    cairo_pattern_t* pattern = cairo_get_source(cr);
    cairo_pattern_set_filter(pattern, CAIRO_FILTER_BEST);
    cairo_pattern_set_extend(pattern, CAIRO_EXTEND_PAD);
    cairo_rectangle(cr, 0, 0, cairo_image_surface_get_width(art), cairo_image_surface_get_height(art));
    cairo_fill(cr);
    cairo_restore(cr);
}

int logoWidth() { return logo() ? cairo_image_surface_get_width(logo()) : 0; }
int logoHeight() { return logo() ? cairo_image_surface_get_height(logo()) : 0; }

void color(cairo_t* cr, uint32_t rgb)
{
    cairo_set_source_rgb(cr, ((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0, (rgb & 0xff) / 255.0);
}

void font(cairo_t* cr, double size, bool bold)
{
    cairo_select_font_face(cr, kFontFamily, CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
}

double advance(cairo_t* cr, const std::string& text)
{
    return TextMeasure::advance(cr, text);
}

void roundRect(cairo_t* cr, double x, double y, double width, double height, double radius)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + width - radius, y + radius, radius, -1.5708, 0);
    cairo_arc(cr, x + width - radius, y + height - radius, radius, 0, 1.5708);
    cairo_arc(cr, x + radius, y + height - radius, radius, 1.5708, 3.14159);
    cairo_arc(cr, x + radius, y + radius, radius, 3.14159, 4.71239);
    cairo_close_path(cr);
}

void fillRect(cairo_t* cr, const ChatRect& rect, double radius, uint32_t rgb)
{
    roundRect(cr, rect.x, rect.y, rect.width, rect.height, radius);
    color(cr, rgb);
    cairo_fill(cr);
}

// The pressed look: everything drawn between pressIn and pressOut shrinks about the middle of rect by amount.
void pressIn(cairo_t* cr, const ChatRect& rect, double amount)
{
    cairo_save(cr);
    if (amount <= 0)
        return;
    double scale = ChatPressed::scaleFor(amount);
    double cx = rect.x + rect.width / 2.0;
    double cy = rect.y + rect.height / 2.0;
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, scale, scale);
    cairo_translate(cr, -cx, -cy);
}

void pressOut(cairo_t* cr)
{
    cairo_restore(cr);
}

// Where each code point of clean text starts, and its end.
std::vector<size_t> pointStarts(const std::string& text)
{
    std::vector<size_t> starts;
    for (size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xc0) != 0x80)
            starts.push_back(i);
    }
    starts.push_back(text.size());
    return starts;
}

// text cut to fit width with "..." on the end, in the current font.
std::string fit(cairo_t* cr, const std::string& text, double width)
{
    if (advance(cr, text) <= width)
        return text;
    auto starts = pointStarts(text);
    size_t count = starts.size() - 1;
    while (count > 0) {
        std::string cut = text.substr(0, starts[--count]) + kEllipsis;
        if (advance(cr, cut) <= width)
            return cut;
    }
    return kEllipsis;
}

void show(cairo_t* cr, double x, double baseline, const std::string& text)
{
    cairo_move_to(cr, x, baseline);
    cairo_show_text(cr, text.c_str());
}

constexpr uint32_t kFirstTint = 0x2a2338;
constexpr uint32_t kFirstTagFill = 0x533787;
constexpr uint32_t kBroadcaster = 0xe91916;
constexpr uint32_t kModerator = 0x00ad03;
constexpr uint32_t kVip = 0xe005b9;
constexpr uint32_t kSubscriber = 0x8205b4;

// Emote chips get one of these by id, so the same emote is the same color.
constexpr uint32_t kChipColors[] = { 0x2f80c8, 0x2e8b57, 0x6c4bc4, 0xd0851a, 0x3a9d9d, 0xb0457a };

void badge(cairo_t* cr, uint8_t which, double x, double y)
{
    double size = ChatText::kBadge;
    switch (which) {
    case kBadgeBroadcaster:
        roundRect(cr, x, y, size, size, 3);
        color(cr, kBroadcaster);
        cairo_fill(cr);
        // A camera: body and lens.
        cairo_rectangle(cr, x + 2.5, y + 4.5, 6.5, 5);
        cairo_move_to(cr, x + 9, y + 7);
        cairo_line_to(cr, x + 12, y + 4.5);
        cairo_line_to(cr, x + 12, y + 9.5);
        cairo_close_path(cr);
        color(cr, 0xffffff);
        cairo_fill(cr);
        break;
    case kBadgeModerator:
        roundRect(cr, x, y, size, size, 3);
        color(cr, kModerator);
        cairo_fill(cr);
        // A sword, point up and right.
        cairo_set_line_width(cr, 1.6);
        color(cr, 0xffffff);
        cairo_move_to(cr, x + 3.5, y + 10.5);
        cairo_line_to(cr, x + 10.5, y + 3.5);
        cairo_move_to(cr, x + 3, y + 8);
        cairo_line_to(cr, x + 6, y + 11);
        cairo_stroke(cr);
        break;
    case kBadgeVip:
        cairo_move_to(cr, x + size / 2, y);
        cairo_line_to(cr, x + size, y + size / 2);
        cairo_line_to(cr, x + size / 2, y + size);
        cairo_line_to(cr, x, y + size / 2);
        cairo_close_path(cr);
        color(cr, kVip);
        cairo_fill(cr);
        break;
    case kBadgeSubscriber:
        cairo_arc(cr, x + size / 2, y + size / 2, size / 2, 0, 6.28319);
        color(cr, kSubscriber);
        cairo_fill(cr);
        cairo_arc(cr, x + size / 2, y + size / 2, size / 2 - 3.5, 0, 6.28319);
        color(cr, kLink);
        cairo_fill(cr);
        break;
    }
}

// A badge's picture, the page's own url for it, drawn at the badge's size. Nothing while it loads.
void badgePicture(cairo_t* cr, const std::string& url, double x, double y)
{
    if (!avatarURLOk(url))
        return;
    cairo_surface_t* image = EmoteImages::picture(avatarKey("badge", url), url);
    if (!image)
        return;
    double scale = ChatText::kBadge / std::max(1, cairo_image_surface_get_height(image));
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, scale, scale);
    cairo_set_source_surface(cr, image, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_restore(cr);
}

uint32_t chipColor(const std::string& id)
{
    uint32_t hash = 0;
    for (unsigned char c : id)
        hash = hash * 31 + c;
    return kChipColors[hash % (sizeof(kChipColors) / sizeof(kChipColors[0]))];
}

void showPart(cairo_t* cr, double x, double baseline, const std::string& text, size_t start, size_t length)
{
    std::string part = text.substr(start, length);
    show(cr, x, baseline, part);
}

// One laid out line with its top at y.
void drawLine(cairo_t* cr, const ChatLine& line, const std::vector<ChatRow>& laidRows, uint16_t height, double y)
{
    using Kind = ChatPiece::Kind;
    if (line.first) {
        color(cr, kFirstTint);
        cairo_rectangle(cr, 0, y, kWidth, height);
        cairo_fill(cr);
        color(cr, kLink);
        cairo_rectangle(cr, 0, y, 3, height);
        cairo_fill(cr);
    }
    if (line.reply) {
        // A hooked arrow, then who and what it answers.
        color(cr, kMuted);
        cairo_set_line_width(cr, 1.2);
        cairo_move_to(cr, kChatLeft + 2.5, y + 3);
        cairo_line_to(cr, kChatLeft + 2.5, y + 9.5);
        cairo_line_to(cr, kChatLeft + 10, y + 9.5);
        cairo_stroke(cr);
        cairo_move_to(cr, kChatLeft + 7.5, y + 7);
        cairo_line_to(cr, kChatLeft + 10.5, y + 9.5);
        cairo_line_to(cr, kChatLeft + 7.5, y + 12);
        cairo_stroke(cr);
        font(cr, 12, false);
        std::string text = "Replying to @" + line.replyName + (line.replyText.empty() ? "" : ": " + line.replyText);
        show(cr, kChatLeft + 14, y + 12, fit(cr, text, kChatWidth - 14));
        y += ChatText::kReplyHeight;
    }
    for (auto& row : laidRows) {
        double baseline = y + 15.5;
        for (auto& piece : row.pieces) {
            double x = kChatLeft + piece.x;
            switch (piece.kind) {
            case Kind::FirstTag:
                roundRect(cr, x, y + 3, piece.width, 16, 3);
                color(cr, kFirstTagFill);
                cairo_fill(cr);
                font(cr, 11, false);
                color(cr, kText);
                show(cr, x + ChatText::kFirstTagPad, y + 15, ChatText::kFirstTag);
                break;
            case Kind::Badge:
                if (line.badgeUrls.empty())
                    badge(cr, piece.badge, x, y + 3.5);
                else
                    badgePicture(cr, line.badgeUrls[piece.emote], x, y + 3.5);
                break;
            case Kind::Name: {
                font(cr, kChatText, true);
                color(cr, line.color);
                show(cr, x, baseline, piece.badge ? fit(cr, line.name, piece.width + 0.5) : line.name);
                if (!line.action) {
                    font(cr, kChatText, false);
                    color(cr, kText);
                    show(cr, x + piece.width, baseline, ":");
                }
                break;
            }
            case Kind::Text:
                font(cr, kChatText, false);
                color(cr, line.action ? line.color : kText);
                showPart(cr, x, baseline, line.text, piece.start, piece.length);
                break;
            case Kind::Emote: {
                const ChatEmote& emote = line.emotes[piece.emote];
                if (cairo_surface_t* image = EmoteImages::get(emote.id)) {
                    double scale = ChatText::kEmoteImage / std::max(1, cairo_image_surface_get_height(image));
                    cairo_save(cr);
                    cairo_translate(cr, x, y + 0.5);
                    cairo_scale(cr, scale, scale);
                    cairo_set_source_surface(cr, image, 0, 0);
                    cairo_paint(cr);
                    cairo_restore(cr);
                    break;
                }
                roundRect(cr, x + 1, y + 1.5, piece.width - 2, 18, 4);
                color(cr, chipColor(emote.id));
                cairo_fill(cr);
                font(cr, 13, false);
                color(cr, 0xffffff);
                std::string name = line.text.substr(piece.start, piece.length);
                show(cr, x + ChatText::kChipPad, y + 15, piece.badge ? fit(cr, name, piece.width - 2 * ChatText::kChipPad + 0.5) : name);
                break;
            }
            case Kind::Deleted:
                font(cr, kChatText, false);
                color(cr, kMuted);
                show(cr, x, baseline, ChatText::kDeleted);
                break;
            }
        }
        y += ChatText::kPitch;
    }
}

// The lines between top and bottom, newest at the bottom, offset pixels up from the newest. whole
// leaves out a line that doesn't fit all the way.
void drawLines(cairo_t* cr, const ChatLog& log, int top, int bottom, double offset, bool whole)
{
    if (!log.size()) {
        font(cr, kChatText, false);
        color(cr, kMuted);
        show(cr, kChatLeft, bottom - 6, "Welcome to the chat room!");
        return;
    }
    cairo_save(cr);
    cairo_rectangle(cr, 0, top, kWidth, bottom - top);
    cairo_clip(cr);
    double y = bottom + offset;
    for (size_t i = log.size(); i-- > 0 && y > top;) {
        const ChatLine& line = log.at(i);
        double lineTop = y - line.height;
        if (whole && lineTop < top)
            break;
        if (lineTop < bottom)
            drawLine(cr, line, line.rows, line.height, lineTop);
        y = lineTop;
    }
    cairo_restore(cr);
}

// The right edge, in screen pixels, of the text drawLines puts in top..bottom with whole lines:
// the widest piece of every visible line, its reply row at its measured width.
int linesRight(cairo_t* cr, const ChatLog& log, int top, int bottom)
{
    double right = 0;
    if (!log.size()) {
        font(cr, kChatText, false);
        right = kChatLeft + advance(cr, "Welcome to the chat room!");
    }
    double y = bottom;
    for (size_t i = log.size(); i-- > 0 && y > top;) {
        const ChatLine& line = log.at(i);
        double lineTop = y - line.height;
        if (lineTop < top)
            break;
        if (line.reply) {
            font(cr, 12, false);
            std::string text = "Replying to @" + line.replyName + (line.replyText.empty() ? "" : ": " + line.replyText);
            right = std::max(right, kChatLeft + 14 + advance(cr, fit(cr, text, kChatWidth - 14)));
        }
        for (auto& row : line.rows) {
            for (auto& piece : row.pieces)
                right = std::max(right, kChatLeft + static_cast<double>(piece.x) + piece.width);
        }
        y = lineTop;
    }
    return static_cast<int>(std::ceil(right));
}

void drawPill(cairo_t* cr, const GamePadChat& chat)
{
    const ChatScroll& scroll = chat.scroll();
    if (!scroll.pill())
        return;
    double amount = chat.pressAmount(ChatPressed::Target::Pill);
    pressIn(cr, kPill, amount);
    font(cr, 14, true);
    char text[48];
    snprintf(text, sizeof(text), scroll.unseen() == 1 ? "1 new message" : "%u new messages", static_cast<unsigned>(std::min(scroll.unseen(), 999)));
    double width = advance(cr, text) + 44;
    double x = kPill.x + (kPill.width - width) / 2;
    double y = kPill.y + (kPill.height - 32) / 2.0;
    roundRect(cr, x, y, width, 32, 16);
    color(cr, ChatPressed::shade(kBrand, amount));
    cairo_fill(cr);
    color(cr, kText);
    show(cr, x + 16, y + 21, text);
    // A down arrow on the right.
    cairo_set_line_width(cr, 2);
    double ax = x + width - 20;
    cairo_move_to(cr, ax - 4, y + 13);
    cairo_line_to(cr, ax, y + 18);
    cairo_line_to(cr, ax + 4, y + 13);
    cairo_stroke(cr);
    pressOut(cr);
}

// The scroll bar on the chat's right, the GamePad browser's indicator look: a gray pill with a
// light edge at 120 of 255, times the fade.
void drawScrollBar(cairo_t* cr, const GamePadChat& chat)
{
    double alpha = chat.scrollBarAlpha();
    ChatThumb thumb = chatThumb(chat.scroll().offset(), chat.scrollMost(), kChatBottom - kChatTop, kTrackTop, kTrackHeight, kThumbShortest);
    if (alpha <= 0 || !thumb.shown)
        return;
    cairo_push_group(cr);
    roundRect(cr, kWidth - kThumbRight - kThumbWidth + 0.75, thumb.y + 0.75, kThumbWidth - 1.5, thumb.length - 1.5, (kThumbWidth - 1.5) / 2);
    color(cr, 0x808080);
    cairo_fill_preserve(cr);
    color(cr, 0xffffff);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, alpha * 120 / 255);
}

std::string viewersText(long viewers)
{
    std::string digits = std::to_string(viewers);
    std::string out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0)
            out += ',';
        out += digits[i];
    }
    return out + (viewers == 1 ? " viewer" : " viewers");
}

// A see-through hole the GamePad's video box shows through, since the screen draws this image over it.
void videoHole(cairo_t* cr, const ChatRect& rect)
{
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_rectangle(cr, rect.x, rect.y, rect.width, rect.height);
    cairo_fill(cr);
    cairo_restore(cr);
}

// The Miiverse share icon's path, even-odd, in its 3 4 19 17.8 viewBox.
void drawShare(cairo_t* cr, const ChatLayout::Header& header, double amount)
{
    cairo_save(cr);
    cairo_translate(cr, header.shareX + header.shareWidth / 2, header.shareY + header.shareHeight / 2);
    double scale = ChatPressed::scaleFor(amount);
    cairo_scale(cr, scale, scale);
    cairo_translate(cr, -header.shareWidth / 2, -header.shareHeight / 2);
    cairo_scale(cr, header.shareWidth / 19, header.shareHeight / 17.8);
    cairo_translate(cr, -3, -4);
    cairo_new_path(cr);
    cairo_move_to(cr, 10.39, 21.44);
    cairo_curve_to(cr, 9.99, 21.38, 9.46, 21.23, 9.35, 21.15);
    cairo_curve_to(cr, 9.3, 21.11, 9.17, 21, 9.06, 20.9);
    cairo_line_to(cr, 8.86, 20.72);
    cairo_line_to(cr, 7.39, 20.69);
    cairo_curve_to(cr, 5.94, 20.67, 5.4, 20.61, 5.07, 20.45);
    cairo_curve_to(cr, 4.99, 20.4, 4.88, 20.37, 4.83, 20.37);
    cairo_curve_to(cr, 4.79, 20.37, 4.62, 20.23, 4.45, 20.07);
    cairo_curve_to(cr, 4.22, 19.83, 4.13, 19.7, 4.05, 19.42);
    cairo_curve_to(cr, 3.95, 19.08, 3.95, 19.06, 4.04, 18.65);
    cairo_curve_to(cr, 4.17, 18.12, 4.14, 18.02, 3.83, 17.97);
    cairo_curve_to(cr, 3.51, 17.91, 3.23, 17.76, 2.95, 17.48);
    cairo_curve_to(cr, 2.22, 16.77, 2.26, 15.8, 3.05, 15.03);
    cairo_curve_to(cr, 3.21, 14.88, 3.4, 14.64, 3.47, 14.5);
    cairo_curve_to(cr, 3.55, 14.35, 3.66, 14.15, 3.72, 14.04);
    cairo_curve_to(cr, 4.06, 13.46, 4.13, 13.28, 4.1, 13.13);
    cairo_curve_to(cr, 4.08, 13.04, 4.05, 12.97, 4.03, 12.97);
    cairo_curve_to(cr, 3.99, 12.97, 3.82, 12.62, 3.66, 12.21);
    cairo_curve_to(cr, 3.61, 12.08, 3.53, 11.73, 3.47, 11.43);
    cairo_curve_to(cr, 3.38, 10.91, 3.38, 10.86, 3.47, 10.3);
    cairo_curve_to(cr, 3.57, 9.73, 3.63, 9.56, 3.86, 9.1);
    cairo_curve_to(cr, 4.02, 8.78, 4.39, 8.3, 4.63, 8.12);
    cairo_curve_to(cr, 5.17, 7.69, 6.02, 7.38, 6.62, 7.38);
    cairo_curve_to(cr, 6.95, 7.38, 7.72, 7.56, 7.85, 7.66);
    cairo_curve_to(cr, 7.98, 7.78, 8.15, 7.67, 8.18, 7.44);
    cairo_curve_to(cr, 8.22, 7.23, 8.25, 7.14, 8.49, 6.61);
    cairo_curve_to(cr, 8.64, 6.3, 9.11, 5.67, 9.36, 5.46);
    cairo_curve_to(cr, 9.45, 5.38, 9.56, 5.29, 9.59, 5.26);
    cairo_curve_to(cr, 9.87, 5.01, 10.52, 4.69, 10.99, 4.57);
    cairo_curve_to(cr, 11.16, 4.53, 11.39, 4.47, 11.5, 4.44);
    cairo_curve_to(cr, 12.21, 4.32, 13.01, 4.51, 13.66, 4.8);
    cairo_curve_to(cr, 14.12, 5.02, 14.7, 5.47, 15, 5.86);
    cairo_curve_to(cr, 15.39, 6.36, 15.65, 6.88, 15.84, 7.52);
    cairo_curve_to(cr, 15.86, 7.66, 15.9, 7.79, 15.94, 7.8);
    cairo_curve_to(cr, 15.97, 7.82, 16.2, 7.76, 16.45, 7.69);
    cairo_curve_to(cr, 17.93, 7.22, 19.57, 7.92, 20.29, 9.33);
    cairo_curve_to(cr, 20.41, 9.57, 20.51, 9.81, 20.51, 9.86);
    cairo_curve_to(cr, 20.51, 9.91, 20.55, 10.05, 20.59, 10.17);
    cairo_curve_to(cr, 20.82, 10.8, 20.58, 12.08, 20.1, 12.78);
    cairo_curve_to(cr, 19.91, 13.07, 19.91, 13.11, 20.08, 13.43);
    cairo_curve_to(cr, 20.15, 13.56, 20.35, 13.93, 20.51, 14.25);
    cairo_curve_to(cr, 20.67, 14.57, 20.92, 14.95, 21.06, 15.09);
    cairo_curve_to(cr, 21.45, 15.51, 21.59, 15.83, 21.59, 16.36);
    cairo_curve_to(cr, 21.59, 16.72, 21.56, 16.85, 21.44, 17.08);
    cairo_curve_to(cr, 21.31, 17.35, 20.93, 17.77, 20.83, 17.77);
    cairo_curve_to(cr, 20.8, 17.77, 20.73, 17.8, 20.68, 17.84);
    cairo_curve_to(cr, 20.63, 17.88, 20.47, 17.95, 20.31, 17.99);
    cairo_curve_to(cr, 19.89, 18.09, 19.88, 18.13, 20, 18.59);
    cairo_curve_to(cr, 20.12, 19.02, 20.11, 19.28, 19.94, 19.66);
    cairo_curve_to(cr, 19.77, 20.06, 19.17, 20.48, 18.67, 20.56);
    cairo_curve_to(cr, 18.54, 20.58, 18.31, 20.62, 18.16, 20.65);
    cairo_curve_to(cr, 18, 20.68, 17.3, 20.7, 16.6, 20.7);
    cairo_curve_to(cr, 15.9, 20.7, 15.28, 20.7, 15.22, 20.71);
    cairo_curve_to(cr, 15.17, 20.71, 15.08, 20.76, 15.03, 20.83);
    cairo_curve_to(cr, 14.79, 21.11, 14.25, 21.34, 13.54, 21.44);
    cairo_curve_to(cr, 13.14, 21.5, 10.77, 21.5, 10.39, 21.44);
    cairo_line_to(cr, 10.39, 21.44);
    cairo_close_path(cr);
    cairo_move_to(cr, 11.56, 20.23);
    cairo_curve_to(cr, 11.7, 20.15, 11.72, 20.11, 11.72, 19.93);
    cairo_curve_to(cr, 11.72, 19.81, 11.69, 19.66, 11.64, 19.6);
    cairo_curve_to(cr, 11.57, 19.52, 11.56, 19.27, 11.56, 18.35);
    cairo_curve_to(cr, 11.56, 17.73, 11.58, 17.2, 11.6, 17.18);
    cairo_curve_to(cr, 11.63, 17.17, 11.81, 17.15, 12, 17.14);
    cairo_curve_to(cr, 12.26, 17.13, 12.37, 17.15, 12.41, 17.21);
    cairo_curve_to(cr, 12.44, 17.25, 12.46, 17.76, 12.46, 18.34);
    cairo_curve_to(cr, 12.46, 19.15, 12.44, 19.42, 12.38, 19.54);
    cairo_curve_to(cr, 12.24, 19.8, 12.26, 20.12, 12.43, 20.23);
    cairo_curve_to(cr, 12.64, 20.37, 13.48, 20.33, 13.65, 20.18);
    cairo_curve_to(cr, 13.84, 20, 13.8, 19.8, 13.5, 19.49);
    cairo_curve_to(cr, 13.21, 19.18, 13.22, 19.33, 13.39, 18.08);
    cairo_curve_to(cr, 13.44, 17.74, 13.5, 17.23, 13.53, 16.95);
    cairo_curve_to(cr, 13.57, 16.67, 13.62, 16.2, 13.66, 15.91);
    cairo_curve_to(cr, 13.72, 15.41, 13.7, 14.79, 13.62, 14.05);
    cairo_curve_to(cr, 13.57, 13.67, 13.66, 13.55, 13.79, 13.82);
    cairo_curve_to(cr, 13.89, 14.04, 14.1, 14.43, 14.38, 14.91);
    cairo_curve_to(cr, 14.56, 15.23, 14.57, 15.26, 14.53, 15.66);
    cairo_curve_to(cr, 14.49, 16.02, 14.5, 16.09, 14.61, 16.27);
    cairo_curve_to(cr, 14.91, 16.75, 15.62, 16.8, 15.98, 16.37);
    cairo_curve_to(cr, 16.31, 15.96, 16.24, 15.58, 15.74, 15.16);
    cairo_curve_to(cr, 15.5, 14.96, 15.4, 14.81, 15.01, 14.02);
    cairo_curve_to(cr, 14.46, 12.9, 14.4, 12.79, 13.85, 11.98);
    cairo_line_to(cr, 13.41, 11.33);
    cairo_line_to(cr, 13.81, 10.91);
    cairo_curve_to(cr, 14.03, 10.68, 14.3, 10.33, 14.41, 10.13);
    cairo_curve_to(cr, 14.62, 9.75, 14.84, 8.97, 14.84, 8.58);
    cairo_curve_to(cr, 14.84, 8.17, 14.67, 7.47, 14.46, 7.09);
    cairo_curve_to(cr, 13.58, 5.4, 11.36, 5.05, 10.05, 6.38);
    cairo_curve_to(cr, 8.85, 7.61, 8.89, 9.61, 10.15, 10.87);
    cairo_curve_to(cr, 10.62, 11.34, 10.64, 11.22, 9.97, 12.23);
    cairo_curve_to(cr, 9.72, 12.62, 9.28, 13.4, 9, 13.97);
    cairo_curve_to(cr, 8.67, 14.63, 8.43, 15.04, 8.33, 15.11);
    cairo_curve_to(cr, 7.98, 15.38, 7.92, 15.44, 7.87, 15.64);
    cairo_curve_to(cr, 7.78, 15.94, 7.85, 16.2, 8.07, 16.42);
    cairo_curve_to(cr, 8.7, 17.02, 9.73, 16.41, 9.46, 15.59);
    cairo_curve_to(cr, 9.39, 15.39, 9.4, 15.36, 9.74, 14.68);
    cairo_curve_to(cr, 10.18, 13.8, 10.35, 13.54, 10.4, 13.67);
    cairo_curve_to(cr, 10.42, 13.72, 10.42, 13.86, 10.4, 13.97);
    cairo_curve_to(cr, 10.3, 14.58, 10.26, 15.12, 10.28, 15.4);
    cairo_curve_to(cr, 10.34, 15.99, 10.48, 17.24, 10.56, 17.8);
    cairo_curve_to(cr, 10.61, 18.11, 10.66, 18.51, 10.68, 18.7);
    cairo_curve_to(cr, 10.7, 18.88, 10.73, 19.06, 10.74, 19.1);
    cairo_curve_to(cr, 10.76, 19.14, 10.65, 19.3, 10.51, 19.46);
    cairo_curve_to(cr, 10.19, 19.82, 10.15, 20.09, 10.41, 20.22);
    cairo_curve_to(cr, 10.62, 20.34, 11.34, 20.34, 11.56, 20.23);
    cairo_line_to(cr, 11.56, 20.23);
    cairo_close_path(cr);
    cairo_move_to(cr, 6.29, 19.42);
    cairo_curve_to(cr, 6.41, 19.32, 6.41, 19.29, 6.35, 19.08);
    cairo_curve_to(cr, 6.26, 18.78, 6.26, 17.31, 6.35, 17.22);
    cairo_curve_to(cr, 6.44, 17.13, 6.88, 17.13, 6.95, 17.22);
    cairo_curve_to(cr, 7.05, 17.34, 7.07, 18.74, 6.98, 18.95);
    cairo_curve_to(cr, 6.88, 19.21, 6.89, 19.33, 7.03, 19.43);
    cairo_curve_to(cr, 7.2, 19.55, 7.66, 19.55, 7.88, 19.43);
    cairo_curve_to(cr, 8.08, 19.33, 8.06, 19.19, 7.81, 18.93);
    cairo_curve_to(cr, 7.62, 18.73, 7.61, 18.63, 7.72, 18.04);
    cairo_curve_to(cr, 7.89, 17.2, 7.9, 17.28, 7.62, 17.03);
    cairo_curve_to(cr, 7.23, 16.67, 7.07, 16.33, 7.07, 15.83);
    cairo_curve_to(cr, 7.07, 15.52, 7.1, 15.35, 7.18, 15.19);
    cairo_curve_to(cr, 7.32, 14.92, 7.72, 14.54, 8.03, 14.39);
    cairo_curve_to(cr, 8.15, 14.32, 8.27, 14.24, 8.28, 14.2);
    cairo_curve_to(cr, 8.29, 14.16, 8.17, 13.91, 8, 13.64);
    cairo_curve_to(cr, 7.84, 13.37, 7.7, 13.12, 7.7, 13.09);
    cairo_curve_to(cr, 7.7, 13.05, 7.83, 12.88, 7.99, 12.71);
    cairo_curve_to(cr, 8.33, 12.33, 8.52, 11.93, 8.63, 11.33);
    cairo_curve_to(cr, 8.71, 10.93, 8.71, 10.83, 8.63, 10.43);
    cairo_curve_to(cr, 8.51, 9.81, 8.36, 9.5, 7.99, 9.13);
    cairo_curve_to(cr, 7.61, 8.74, 7.18, 8.55, 6.65, 8.55);
    cairo_curve_to(cr, 5.46, 8.54, 4.59, 9.52, 4.58, 10.87);
    cairo_curve_to(cr, 4.58, 11.63, 4.79, 12.19, 5.26, 12.71);
    cairo_curve_to(cr, 5.46, 12.93, 5.53, 13.05, 5.51, 13.12);
    cairo_curve_to(cr, 5.49, 13.18, 5.3, 13.51, 5.09, 13.87);
    cairo_curve_to(cr, 4.89, 14.23, 4.59, 14.75, 4.44, 15.03);
    cairo_curve_to(cr, 4.27, 15.35, 4.06, 15.63, 3.88, 15.8);
    cairo_curve_to(cr, 3.63, 16.03, 3.6, 16.08, 3.6, 16.29);
    cairo_curve_to(cr, 3.6, 16.83, 4.26, 17.08, 4.67, 16.69);
    cairo_curve_to(cr, 4.83, 16.55, 4.86, 16.4, 4.79, 16.14);
    cairo_curve_to(cr, 4.75, 15.99, 4.78, 15.89, 4.93, 15.58);
    cairo_curve_to(cr, 5.13, 15.16, 5.35, 14.89, 5.39, 15.01);
    cairo_curve_to(cr, 5.41, 15.05, 5.41, 15.25, 5.39, 15.45);
    cairo_curve_to(cr, 5.36, 15.9, 5.47, 17.47, 5.58, 18.04);
    cairo_curve_to(cr, 5.69, 18.63, 5.68, 18.69, 5.46, 18.96);
    cairo_curve_to(cr, 5.35, 19.09, 5.26, 19.23, 5.26, 19.27);
    cairo_curve_to(cr, 5.26, 19.51, 6.03, 19.62, 6.29, 19.42);
    cairo_close_path(cr);
    cairo_move_to(cr, 17, 19.42);
    cairo_curve_to(cr, 17.12, 19.32, 17.13, 19.3, 17.06, 19.09);
    cairo_curve_to(cr, 17.02, 18.97, 16.97, 18.56, 16.95, 18.17);
    cairo_curve_to(cr, 16.92, 17.37, 16.94, 17.32, 17.36, 17.32);
    cairo_curve_to(cr, 17.78, 17.32, 17.8, 17.36, 17.77, 18.2);
    cairo_curve_to(cr, 17.76, 18.6, 17.73, 19.03, 17.7, 19.15);
    cairo_curve_to(cr, 17.65, 19.44, 17.76, 19.52, 18.17, 19.52);
    cairo_curve_to(cr, 18.75, 19.52, 18.91, 19.3, 18.58, 18.95);
    cairo_curve_to(cr, 18.38, 18.73, 18.37, 18.54, 18.49, 17.95);
    cairo_curve_to(cr, 18.59, 17.48, 18.72, 16.43, 18.72, 16.02);
    cairo_curve_to(cr, 18.72, 15.85, 18.7, 15.52, 18.68, 15.29);
    cairo_line_to(cr, 18.63, 14.86);
    cairo_line_to(cr, 18.78, 15.03);
    cairo_curve_to(cr, 18.86, 15.12, 19.01, 15.38, 19.13, 15.6);
    cairo_curve_to(cr, 19.29, 15.93, 19.32, 16.03, 19.27, 16.12);
    cairo_curve_to(cr, 19.15, 16.33, 19.2, 16.52, 19.41, 16.72);
    cairo_curve_to(cr, 19.56, 16.88, 19.65, 16.92, 19.82, 16.92);
    cairo_curve_to(cr, 20.19, 16.92, 20.45, 16.68, 20.45, 16.34);
    cairo_curve_to(cr, 20.45, 16.15, 20.42, 16.08, 20.2, 15.88);
    cairo_curve_to(cr, 20.02, 15.72, 19.85, 15.43, 19.55, 14.86);
    cairo_curve_to(cr, 19.33, 14.43, 19.01, 13.82, 18.84, 13.52);
    cairo_curve_to(cr, 18.66, 13.21, 18.53, 12.94, 18.54, 12.92);
    cairo_curve_to(cr, 18.55, 12.89, 18.69, 12.73, 18.85, 12.55);
    cairo_curve_to(cr, 19.01, 12.38, 19.22, 12.07, 19.32, 11.86);
    cairo_curve_to(cr, 19.49, 11.5, 19.51, 11.43, 19.51, 10.88);
    cairo_curve_to(cr, 19.51, 10.33, 19.49, 10.26, 19.33, 9.91);
    cairo_curve_to(cr, 19.11, 9.46, 18.71, 9.07, 18.25, 8.86);
    cairo_curve_to(cr, 17.98, 8.73, 17.85, 8.71, 17.39, 8.71);
    cairo_curve_to(cr, 16.89, 8.71, 16.83, 8.72, 16.47, 8.9);
    cairo_curve_to(cr, 15.1, 9.58, 14.84, 11.42, 15.96, 12.57);
    cairo_curve_to(cr, 16.12, 12.74, 16.26, 12.91, 16.26, 12.96);
    cairo_curve_to(cr, 16.26, 13, 16.12, 13.27, 15.95, 13.56);
    cairo_curve_to(cr, 15.78, 13.85, 15.64, 14.12, 15.64, 14.15);
    cairo_curve_to(cr, 15.64, 14.18, 15.76, 14.27, 15.92, 14.35);
    cairo_curve_to(cr, 16.59, 14.69, 16.94, 15.2, 16.94, 15.84);
    cairo_curve_to(cr, 16.94, 16.3, 16.81, 16.59, 16.43, 16.95);
    cairo_line_to(cr, 16.14, 17.23);
    cairo_line_to(cr, 16.18, 17.63);
    cairo_curve_to(cr, 16.2, 17.85, 16.25, 18.14, 16.29, 18.28);
    cairo_curve_to(cr, 16.4, 18.62, 16.39, 18.71, 16.26, 18.84);
    cairo_curve_to(cr, 16.08, 19.03, 15.96, 19.23, 16, 19.33);
    cairo_curve_to(cr, 16.08, 19.54, 16.77, 19.6, 17, 19.42);
    cairo_close_path(cr);
    cairo_move_to(cr, 12.82, 8.31);
    cairo_curve_to(cr, 12.6, 8.13, 12.54, 7.9, 12.66, 7.66);
    cairo_curve_to(cr, 12.77, 7.45, 12.9, 7.38, 13.17, 7.38);
    cairo_curve_to(cr, 13.63, 7.38, 13.83, 7.94, 13.49, 8.28);
    cairo_curve_to(cr, 13.28, 8.49, 13.06, 8.5, 12.82, 8.31);
    cairo_close_path(cr);
    cairo_move_to(cr, 10.67, 8.42);
    cairo_curve_to(cr, 10.28, 8.26, 10.19, 7.83, 10.47, 7.54);
    cairo_curve_to(cr, 10.7, 7.31, 10.99, 7.31, 11.22, 7.54);
    cairo_curve_to(cr, 11.5, 7.82, 11.42, 8.23, 11.04, 8.42);
    cairo_curve_to(cr, 10.85, 8.52, 10.89, 8.52, 10.67, 8.42);
    cairo_close_path(cr);
    cairo_move_to(cr, 11.32, 10.4);
    cairo_curve_to(cr, 11.17, 10.32, 11, 10.18, 10.93, 10.09);
    cairo_curve_to(cr, 10.81, 9.92, 10.81, 9.91, 10.9, 9.78);
    cairo_curve_to(cr, 11.03, 9.57, 11.25, 9.54, 11.51, 9.68);
    cairo_curve_to(cr, 11.78, 9.84, 12.19, 9.84, 12.48, 9.69);
    cairo_curve_to(cr, 12.75, 9.54, 12.98, 9.56, 13.06, 9.74);
    cairo_curve_to(cr, 13.19, 9.99, 13.05, 10.2, 12.62, 10.43);
    cairo_curve_to(cr, 12.31, 10.59, 11.67, 10.58, 11.32, 10.4);
    cairo_close_path(cr);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    color(cr, ChatPressed::shade(kText, amount));
    cairo_fill(cr);
    pressOut(cr);
}

void drawTop(cairo_t* cr, GamePadChat& chat, bool video)
{
    const ChatInfo& info = chat.info();
    color(cr, kHairline);
    cairo_rectangle(cr, 0, kTopHeight, kWidth, 1);
    cairo_fill(cr);

    // The channel's picture in a ring, a plain disc while it loads or when there's none.
    double radius = kAvatar.width / 2.0;
    double avatarPress = chat.pressAmount(ChatPressed::Target::Avatar);
    pressIn(cr, kAvatar, avatarPress);
    cairo_surface_t* picture = avatarURLOk(info.avatar) ? EmoteImages::picture(avatarKey(info.login, info.avatar), info.avatar) : nullptr;
    // Live pictures sit inside the ring with a small gap, so they shrink by the ring and the gap.
    double inner = info.live ? radius - 4 : radius - 1.5;
    cairo_arc(cr, kAvatar.x + radius, kAvatar.y + radius, inner, 0, 6.28319);
    if (picture) {
        cairo_save(cr);
        cairo_clip_preserve(cr);
        double side = std::max(1, std::min(cairo_image_surface_get_width(picture), cairo_image_surface_get_height(picture)));
        double scale = kAvatar.width / side;
        cairo_translate(cr, kAvatar.x, kAvatar.y);
        cairo_scale(cr, scale, scale);
        cairo_set_source_surface(cr, picture, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        color(cr, ChatPressed::shade(kLink, avatarPress));
        cairo_fill_preserve(cr);
    }
    if (picture && avatarPress > 0) {
        cairo_new_path(cr);
        cairo_arc(cr, kAvatar.x + radius, kAvatar.y + radius, inner, 0, 6.28319);
        cairo_set_source_rgba(cr, 0, 0, 0, ChatPressed::kDim * avatarPress);
        cairo_fill(cr);
    }
    cairo_new_path(cr);
    if (info.live) {
        cairo_pattern_t* ring = cairo_pattern_create_linear(0, kAvatar.y, 0, kAvatar.y + kAvatar.height);
        auto stop = [&](double at, uint32_t rgb) {
            cairo_pattern_add_color_stop_rgb(ring, at, ((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0, (rgb & 0xff) / 255.0);
        };
        stop(0, kRingTop);
        stop(1, kRingBottom);
        cairo_set_source(cr, ring);
        cairo_set_line_width(cr, kLiveRingWidth);
        cairo_arc(cr, kAvatar.x + radius, kAvatar.y + radius, radius - kLiveRingWidth / 2, 0, 6.28319);
        cairo_stroke(cr);
        cairo_pattern_destroy(ring);
    } else {
        color(cr, kBrand);
        cairo_set_line_width(cr, 3);
        cairo_arc(cr, kAvatar.x + radius, kAvatar.y + radius, radius - 1.5, 0, 6.28319);
        cairo_stroke(cr);
    }
    pressOut(cr);
    if (info.live) {
        // The pill sits on the bottom of the ring, centered under the picture, with a page-colored edge.
        font(cr, 11, true);
        double width = advance(cr, "LIVE") + 10;
        double x = kAvatar.x + (kAvatar.width - width) / 2;
        double y = kAvatar.y + kAvatar.height - 8;
        roundRect(cr, x - 2, y - 2, width + 4, kLivePillHeight + 4, 5);
        color(cr, kBackground);
        cairo_fill(cr);
        roundRect(cr, x, y, width, kLivePillHeight, 3);
        color(cr, kLive);
        cairo_fill(cr);
        color(cr, 0xffffff);
        show(cr, x + 5, y + 13, "LIVE");
    }

    double right = kInfoRight;
    std::string name = cleanChatText(info.channel.empty() ? info.login : info.channel);
    font(cr, 20, false);
    cairo_text_extents_t nameInk, letters;
    cairo_text_extents(cr, name.c_str(), &nameInk);
    // Hk measures capitals and ascenders; the font's full ascent includes space above their ink.
    cairo_text_extents(cr, "Hk", &letters);
    double nameAscent = -letters.y_bearing;
    double nameWidth = advance(cr, name);
    double nameRight = nameInk.x_bearing + nameInk.width;
    font(cr, 14, false);
    cairo_text_extents(cr, "Hk", &letters);
    double subAscent = -letters.y_bearing;
    long live = info.live ? info.elapsed(std::chrono::steady_clock::now()) : -1;
    std::string time = live > 0 ? uptimeText(live) : "";
    std::string viewers = info.viewers >= 0 ? viewersText(info.viewers) : "";
    std::string game = cleanChatText(info.game);
    double pipeWidth = advance(cr, " | ");
    double timeWidth = advance(cr, time);
    double viewersWidth = advance(cr, viewers);
    auto layout = [&](double gameWidth) {
        return ChatLayout::header(nameWidth, nameRight, gameWidth, timeWidth, viewersWidth,
            pipeWidth, nameAscent, subAscent, chat.shareOn());
    };
    auto header = layout(advance(cr, game));
    game = header.gameWidth > 0 ? fit(cr, game, header.gameWidth) : "";
    header = layout(advance(cr, game));
    chat.setHeader(header);

    font(cr, 20, false);
    color(cr, kText);
    show(cr, kInfoLeft, kNameBaseline, fit(cr, name, right - kInfoLeft));
    // The page's own order under the channel: the stream's title, then game, time live and viewers.
    if (!info.title.empty()) {
        font(cr, 16, true);
        color(cr, kText);
        show(cr, kInfoLeft, kInfoTop + kInfoLine2, fit(cr, cleanChatText(info.title), right - kInfoLeft));
    }
    font(cr, 14, false);
    double x = kInfoLeft;
    auto part = [&](const std::string& text, uint32_t rgb) {
        color(cr, rgb);
        show(cr, x, kSubBaseline, text);
        x += advance(cr, text);
    };
    auto bar = [&] {
        if (x > kInfoLeft)
            part(" | ", kMuted);
    };
    part(game, kMuted);
    if (!time.empty()) {
        bar();
        part(time, kMuted);
    }
    if (!viewers.empty()) {
        bar();
        part(viewers, kLive);
    }
    if (chat.shareOn()) {
        if (!header.shareOnName)
            bar();
        drawShare(cr, header, chat.pressAmount(ChatPressed::Target::Share));
    }

    // Back to the stream, a "<" in the middle.
    double backPress = chat.pressAmount(ChatPressed::Target::Back);
    pressIn(cr, kBack, backPress);
    fillRect(cr, kBack, 6, ChatPressed::shade(kButton, backPress));
    color(cr, kText);
    cairo_set_line_width(cr, 2.5);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    double cx = kBack.x + kBack.width / 2.0;
    double cy = kBack.y + kBack.height / 2.0;
    cairo_move_to(cr, cx + 4, cy - 9);
    cairo_line_to(cr, cx - 5, cy);
    cairo_line_to(cr, cx + 4, cy + 9);
    cairo_stroke(cr);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
    pressOut(cr);

    // The video's hole, or a stand-in.
    if (video) {
        videoHole(cr, kPreview);
        return;
    }
    fillRect(cr, kPreview, 2, kPreviewFill);
    roundRect(cr, kPreview.x + 0.5, kPreview.y + 0.5, kPreview.width - 1, kPreview.height - 1, 2);
    color(cr, kHairline);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    if (logo()) {
        drawLogo(cr, ChatLogo::inSlot(logoWidth(), logoHeight()));
        return;
    }
    font(cr, 11, false);
    color(cr, kMuted);
    show(cr, kPreview.x + (kPreview.width - advance(cr, "stream")) / 2, kPreview.y + kPreview.height / 2 + 4, "stream");
}

void drawSendBar(cairo_t* cr, const GamePadChat& chat)
{
    double amount = chat.pressAmount(ChatPressed::Target::SendBar);
    pressIn(cr, kSendBar, amount);
    fillRect(cr, kSendBar, 6, ChatPressed::shade(0x3a3a3d, amount));
    font(cr, 18, false);
    bool empty = chat.draft().empty();
    color(cr, empty ? kMuted : kText);
    std::string text = empty ? std::string(kPlaceholder) : fit(cr, cleanChatText(chat.draft()), kSendBar.width - 32);
    show(cr, kSendBar.x + 16, kSendBar.y + 34, text);
    pressOut(cr);
}

void drawNotice(cairo_t* cr, const GamePadChat& chat)
{
    if (chat.notice().empty())
        return;
    ChatRect box = chat.noticeRect();
    fillRect(cr, box, 6, 0x5c1a1a);
    font(cr, kChatText, false);
    color(cr, kText);
    double y = box.y + GamePadChat::kNoticePad + 15;
    for (const auto& row : chat.noticeRows()) {
        show(cr, box.x + 12, y, fit(cr, row, GamePadChat::kNoticeWidth));
        y += GamePadChat::kNoticePitch;
    }
}

void drawChatGlyph(cairo_t* cr, double x, double y)
{
    roundRect(cr, x, y, 14, 11, 2);
    cairo_move_to(cr, x + 3, y + 11);
    cairo_line_to(cr, x + 3, y + 15);
    cairo_line_to(cr, x + 7, y + 11);
    color(cr, kMuted);
    cairo_fill(cr);
}

void drawEmotesButton(cairo_t* cr, const GamePadChat& chat)
{
    double amount = chat.pressAmount(ChatPressed::Target::Emotes);
    pressIn(cr, kEmotes, amount);
    fillRect(cr, kEmotes, 6, ChatPressed::shade(kButton, amount));
    double cx = kEmotes.x + kEmotes.width / 2.0;
    double cy = kEmotes.y + kEmotes.height / 2.0;
    color(cr, kText);
    cairo_set_line_width(cr, 2);
    cairo_arc(cr, cx, cy, 15, 0, 6.28319);
    cairo_stroke(cr);
    cairo_arc(cr, cx - 5, cy - 4, 2, 0, 6.28319);
    cairo_fill(cr);
    cairo_arc(cr, cx + 5, cy - 4, 2, 0, 6.28319);
    cairo_fill(cr);
    cairo_arc(cr, cx, cy + 6, 3, 0, 6.28319);
    cairo_stroke(cr);
    pressOut(cr);
}

// The draft wrapped at code points to rows of width, the last two shown so the end stays in view.
std::vector<std::string> wrapDraft(cairo_t* cr, const std::string& text, double width)
{
    std::vector<std::string> rows;
    auto starts = pointStarts(text);
    size_t from = 0;
    size_t lastSpace = 0;
    for (size_t k = 1; k < starts.size(); ++k) {
        if (text[starts[k - 1]] == ' ')
            lastSpace = k;
        if (advance(cr, text.substr(starts[from], starts[k] - starts[from])) > width && k - 1 > from) {
            size_t cut = lastSpace > from ? lastSpace : k - 1;
            rows.push_back(text.substr(starts[from], starts[cut] - starts[from]));
            from = cut;
        }
    }
    rows.push_back(text.substr(starts[from]));
    return rows;
}

// The emote grid in place of the compose area: the tab row, then the tiles, each the emote's
// picture or, until it comes, its name on a chip.
void drawGrid(cairo_t* cr, const GamePadChat& chat, bool video)
{
    using namespace EmoteLayout;
    using Tab = EmotePicker::Tab;
    const EmotePicker& picker = chat.picker();
    color(cr, kPanel);
    cairo_rectangle(cr, 0, 0, kWidth, kTabHeight);
    cairo_fill(cr);
    color(cr, kHairline);
    cairo_rectangle(cr, 0, kTabHeight, kWidth, 1);
    cairo_fill(cr);
    static const char* const names[] = { "Recent", "Channel", "Global" };
    for (int t = 0; t < EmotePicker::kTabCount; ++t) {
        bool selected = picker.tab() == static_cast<Tab>(t);
        const ChatRect& tab = kTabs[t];
        double amount = chat.pressAmount(ChatPressed::Target::Tab, t);
        pressIn(cr, tab, amount);
        if (selected)
            fillRect(cr, tab, 6, ChatPressed::shade(kBrand, amount));
        font(cr, 15, selected);
        color(cr, ChatPressed::shade(selected ? 0xffffff : kMuted, amount));
        show(cr, tab.x + (tab.width - advance(cr, names[t])) / 2, tab.y + 27, names[t]);
        pressOut(cr);
    }
    double abcPress = chat.pressAmount(ChatPressed::Target::Abc);
    pressIn(cr, kAbc, abcPress);
    fillRect(cr, kAbc, 6, ChatPressed::shade(kButton, abcPress));
    font(cr, 15, true);
    color(cr, kText);
    show(cr, kAbc.x + (kAbc.width - advance(cr, "ABC")) / 2, kAbc.y + 27, "ABC");
    pressOut(cr);
    int noteRight = 0;
    if (chat.tooLong()) {
        font(cr, 13, false);
        color(cr, kLive);
        int left = kTabs[EmotePicker::kTabCount - 1].x + kTabs[EmotePicker::kTabCount - 1].width + 12;
        std::string note = fit(cr, "That won't fit in 500 characters", (video ? kVideo.x : kAbc.x) - 12 - left);
        show(cr, left, kAbc.y + 26, note);
        noteRight = left + static_cast<int>(std::ceil(advance(cr, note)));
    }
    // The video takes the tab bar's gap from the logo.
    if (video)
        videoHole(cr, kVideo);
    else if (logo()) {
        ChatRect gap = ChatLogo::gridGap(noteRight);
        drawLogo(cr, ChatLogo::fit(gap, ChatLogo::padFor(gap), logoWidth(), logoHeight()));
    }

    const auto& list = picker.shown();
    // The tiles asked for between here and the end are the ones on screen: the rest leave the queue.
    EmoteImages::beginPicker();
    if (list.empty()) {
        EmoteImages::endPicker();
        const char* text = "No emotes here";
        std::string detail;
        if (picker.tab() == Tab::Recent)
            text = "Emotes you pick show up here";
        else if (!picker.arrived(picker.tab()))
            text = "Loading emotes";
        else if (!picker.reason(picker.tab()).empty()) {
            text = "Emotes unavailable";
            detail = cleanChatText(picker.reason(picker.tab()));
        }
        font(cr, 16, false);
        color(cr, kMuted);
        double middle = kGrid.y + kGrid.height / 2.0;
        show(cr, (kWidth - advance(cr, text)) / 2, middle, text);
        if (!detail.empty()) {
            font(cr, 12, false);
            detail = fit(cr, detail, kWidth - 40);
            show(cr, (kWidth - advance(cr, detail)) / 2, middle + 22, detail);
        }
        return;
    }
    cairo_save(cr);
    cairo_rectangle(cr, kGrid.x, kGrid.y, kGrid.width, kGrid.height);
    cairo_clip(cr);
    double offset = picker.offset();
    int inset = (kPitch - kTile) / 2;
    size_t firstRow = static_cast<size_t>(offset / kPitch);
    for (size_t row = firstRow; row <= firstRow + kRows; ++row) {
        for (size_t column = 0; column < static_cast<size_t>(kColumns); ++column) {
            size_t index = row * kColumns + column;
            if (index >= list.size())
                break;
            const Emote& emote = list[index];
            double x = kGrid.x + static_cast<double>(column) * kPitch + inset;
            double y = kGrid.y + static_cast<double>(row) * kPitch - offset + inset;
            double amount = chat.pressAmount(ChatPressed::Target::Tile, static_cast<int>(index));
            ChatRect tileRect { static_cast<int>(x), static_cast<int>(y), kTile, kTile };
            if (cairo_surface_t* image = EmoteImages::tile(emote.id)) {
                int side = std::max(cairo_image_surface_get_width(image), cairo_image_surface_get_height(image));
                double scale = static_cast<double>(kTile) / std::max(1, side);
                pressIn(cr, tileRect, amount);
                cairo_translate(cr, x, y);
                cairo_scale(cr, scale, scale);
                cairo_set_source_surface(cr, image, 0, 0);
                cairo_paint_with_alpha(cr, 1 - ChatPressed::kDim * amount);
                pressOut(cr);
                continue;
            }
            pressIn(cr, tileRect, amount);
            roundRect(cr, x, y, kTile, kTile, 6);
            color(cr, ChatPressed::shade(chipColor(emote.id), amount));
            cairo_fill(cr);
            font(cr, 11, false);
            color(cr, 0xffffff);
            std::string name = fit(cr, cleanChatText(emote.name), kTile - 6);
            show(cr, x + (kTile - advance(cr, name)) / 2, y + kTile / 2.0 + 4, name);
            pressOut(cr);
        }
    }
    cairo_restore(cr);
    EmoteImages::endPicker();
    double most = picker.scrollMost();
    if (most > 0) {
        double track = kGrid.height - 8;
        double thumb = std::max(16.0, track * kGrid.height / (most + kGrid.height));
        color(cr, kButton);
        roundRect(cr, kWidth - 5, kGrid.y + 4 + (track - thumb) * offset / most, 3, thumb, 1.5);
        cairo_fill(cr);
    }
}

// The last lines that fit whole between top and bottom, laid out again at width, for the compose
// screen with the video on their right.
void drawNarrowLines(cairo_t* cr, const ChatLog& log, int top, int bottom, double width)
{
    if (!log.size()) {
        drawLines(cr, log, top, bottom, 0, true);
        return;
    }
    static ChatMeasure measure = chatMeasure();
    static ChatNarrowLayout narrow;
    narrow.begin();
    struct Laid {
        const ChatLine* line;
        const ChatNarrowLayout::Entry* entry;
    };
    std::vector<Laid> lines;
    double y = bottom;
    for (size_t i = log.size(); i-- > 0;) {
        const ChatLine& line = log.at(i);
        const auto& entry = narrow.get(line, width, measure);
        if (y - entry.height < top)
            break;
        y -= entry.height;
        lines.push_back({ &line, &entry });
    }
    cairo_save(cr);
    cairo_rectangle(cr, 0, top, kWidth, bottom - top);
    cairo_clip(cr);
    for (size_t i = lines.size(); i-- > 0;) {
        drawLine(cr, *lines[i].line, lines[i].entry->rows, lines[i].entry->height, y);
        y += lines[i].entry->height;
    }
    cairo_restore(cr);
}

void drawCompose(cairo_t* cr, const GamePadChat& chat, bool video)
{
    if (chat.grid()) {
        drawGrid(cr, chat, video);
        return;
    }
    // The picker is closed: no tile of it is wanted.
    EmoteImages::beginPicker();
    EmoteImages::endPicker();
    color(cr, kPanel);
    cairo_rectangle(cr, 0, 0, kWidth, kBarHeight);
    cairo_fill(cr);
    drawChatGlyph(cr, 12, 7);
    font(cr, 14, false);
    color(cr, kMuted);
    const ChatInfo& info = chat.info();
    std::string channel = cleanChatText(info.channel.empty() ? info.login : info.channel);
    // The video stays in its slot over the compose box, and the bar and the lines stop 12 px left of it.
    std::string label = fit(cr, channel.empty() ? std::string("Chat") : "Chatting in " + channel, (video ? kPreview.x - 12 : kWidth - 12) - 34);
    show(cr, 34, 19, label);
    int labelRight = 34 + static_cast<int>(std::ceil(advance(cr, label)));

    if (video) {
        drawNarrowLines(cr, chat.log(), kComposeLinesTop, kComposeBox.y - 2, kPreview.x - 12 - kChatLeft);
        videoHole(cr, kPreview);
    } else {
        drawLines(cr, chat.log(), kComposeLinesTop, kComposeBox.y - 2, 0, true);
        if (logo())
            drawLogo(cr, ChatLogo::inCompose(linesRight(cr, chat.log(), kComposeLinesTop, kComposeBox.y - 2), labelRight, logoWidth(), logoHeight()));
    }

    fillRect(cr, kComposeBox, 6, kBrand);
    fillRect(cr, { kComposeBox.x + 2, kComposeBox.y + 2, kComposeBox.width - 4, kComposeBox.height - 4 }, 5, kBackground);
    drawEmotesButton(cr, chat);

    std::string text = cleanChatText(chat.draft());
    font(cr, kComposeText, false);
    double left = kComposeBox.x + 16;
    double width = kEmotes.x - 12 - left;
    double caretX = left;
    double caretBaseline = kComposeBox.y + 35;
    if (text.empty()) {
        color(cr, kMuted);
        show(cr, left, caretBaseline, kPlaceholder);
    } else {
        auto rows = wrapDraft(cr, text, width);
        size_t first = rows.size() > 2 ? rows.size() - 2 : 0;
        color(cr, kText);
        for (size_t r = first; r < rows.size(); ++r) {
            caretBaseline = kComposeBox.y + 35 + (r - first) * 26;
            show(cr, left, caretBaseline, rows[r]);
            caretX = left + advance(cr, rows[r]);
        }
    }
    color(cr, kText);
    cairo_rectangle(cr, caretX + 1, caretBaseline - kComposeText + 2, 1.5, kComposeText + 3);
    cairo_fill(cr);

    size_t count = pointStarts(text).size() - 1;
    char counter[24];
    snprintf(counter, sizeof(counter), "%u/%d", static_cast<unsigned>(count), kMaxLength);
    font(cr, 12, false);
    color(cr, count >= static_cast<size_t>(kMaxLength) ? kLive : kMuted);
    show(cr, left, kComposeBox.y + kComposeBox.height - 12, counter);
}

} // namespace

bool loadChatLogo(const char* path)
{
    logoTried = true;
    if (logoSurface) {
        cairo_surface_destroy(logoSurface);
        logoSurface = nullptr;
    }
    FILE* file = path ? fopen(path, "rb") : nullptr;
    if (!file)
        return false;
    std::vector<uint8_t> bytes(kEmotePngMostBytes + 1);
    bytes.resize(fread(bytes.data(), 1, bytes.size(), file));
    fclose(file);
    EmoteTile tile;
    std::string why;
    if (!decodeEmotePng(bytes.data(), bytes.size(), tile, why))
        return false;
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, tile.width, tile.height);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        return false;
    }
    cairo_surface_flush(surface);
    unsigned char* row = cairo_image_surface_get_data(surface);
    int stride = cairo_image_surface_get_stride(surface);
    for (int y = 0; y < tile.height; ++y, row += stride)
        memcpy(row, tile.pixels.data() + static_cast<size_t>(y) * tile.width, static_cast<size_t>(tile.width) * 4);
    cairo_surface_mark_dirty(surface);
    logoSurface = surface;
    return true;
}

ChatMeasure chatMeasure()
{
    static cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    static cairo_t* cr = cairo_create(surface);
    return [](const char* text, size_t length, ChatFont which) {
        switch (which) {
        case ChatFont::Regular: font(cr, kChatText, false); break;
        case ChatFont::Bold: font(cr, kChatText, true); break;
        case ChatFont::Chip: font(cr, 13, false); break;
        case ChatFont::Small: font(cr, 11, false); break;
        }
        return TextMeasure::advance(cr, std::string(text, length));
    };
}

void drawChatScreen(void* pixels, int stride, GamePadChat& chat, bool video)
{
    cairo_surface_t* surface = cairo_image_surface_create_for_data(static_cast<unsigned char*>(pixels), CAIRO_FORMAT_ARGB32, kWidth, kHeight, stride);
    cairo_t* cr = cairo_create(surface);
    color(cr, kBackground);
    cairo_paint(cr);
    if (chat.mode() == GamePadChat::Mode::Compose)
        drawCompose(cr, chat, video);
    else {
        drawTop(cr, chat, video);
        drawLines(cr, chat.log(), kChatTop, kChatBottom, chat.scroll().offset(), false);
        drawPill(cr, chat);
        drawScrollBar(cr, chat);
        drawNotice(cr, chat);
        drawSendBar(cr, chat);
    }
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    cairo_surface_destroy(surface);
}

} // namespace TwitchTV
