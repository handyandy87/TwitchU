// The GamePad's chat screen as a state machine, with no drawing and no console calls so the Mac can
// test it: Off while the GamePad mirrors the TV, Chat while it shows the channel and its chat with
// the Send bar, Compose while the system's keys are up under the compose box. EngineThread.cpp
// does what each call answers, and ChatScreen draws what it holds.
//
// The page's chat box keeps the text. Compose brings the keyboard up for that box (through the
// page's own focus when the box has none), the typed text goes into it live, and Send is the box's
// own Enter. So the back arrow key leaves the draft in the box, and a tap on the Send bar opens it
// again. B on the keys deletes a character, as the system keys do.
// The draft goes when the page leaves the channel, moves to another or loads again: draftClears()
// goes up, and the app empties the page's box too. The chat lines go when another channel comes
// after a leave, or the page loads again.
// The emotes button or Minus swaps the compose box for the emote grid, and a tile pastes its name
// into the keys' text.

#pragma once

#include "ChatJSON.h"
#include "ChatLayout.h"
#include "ChatLog.h"
#include "ChatMessages.h"
#include "ChatPressed.h"
#include "ChatScroll.h"
#include "EmoteGrid.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace TwitchTV {

// What the page's wiiu.chat.update() sent, for the chat view's top.
struct ChatInfo {
    std::string channel;
    std::string login;
    std::string game;
    // The stream's title, the one its streamer wrote.
    std::string title;
    std::vector<std::string> tags;
    // -1 when the page doesn't know.
    long viewers { -1 };
    // Seconds the stream had been live when the page sent this, -1 when the page doesn't know, and
    // when this arrived, so the time shown keeps counting.
    long uptime { -1 };
    std::chrono::steady_clock::time_point received { std::chrono::steady_clock::now() };
    bool live { false };
    // The channel's picture, an https URL, or empty.
    std::string avatar;

    // The JSON ChatBridge.h's script makes. False for "null" or anything it can't read, which
    // leaves info as it was.
    static bool parse(const std::string& json, ChatInfo& info);

    // Seconds live at now, -1 when unknown.
    long elapsed(std::chrono::steady_clock::time_point now) const
    {
        if (uptime < 0)
            return -1;
        return uptime + std::chrono::duration_cast<std::chrono::seconds>(now - received).count();
    }
};

// A time on the page's own pattern: minutes and seconds as m:ss, then h:mm:ss, then d:hh:mm:ss.
inline std::string uptimeText(long seconds)
{
    long parts[4] = { seconds / 86400, seconds % 86400 / 3600, seconds % 3600 / 60, seconds % 60 };
    size_t first = 0;
    while (first < 2 && parts[first] == 0)
        ++first;
    std::string out;
    for (size_t i = first; i < 4; ++i) {
        if (i > first && parts[i] < 10)
            out += '0';
        out += std::to_string(parts[i]);
        if (i < 3)
            out += ':';
    }
    return out;
}

class GamePadChat {
public:
    enum class Mode {
        Off,
        Chat,
        Compose,
    };
    // What the app does after a call.
    enum class Do {
        Nothing,
        // The keys-only keyboard for the page's focused chat box, ChatScreen's look.
        ShowKeyboard,
        // Ask the page to focus its chat box ("wiiuchatcompose"); its focus then brings the keys.
        FocusPageBox,
        HideKeyboard,
        // paste() into the keys' text.
        Paste,
        // A tap on the channel's picture: the page opens the channel as its own picture does.
        OpenChannel,
        // Try the player's Miiverse post button; shareClicked() mirrors the page after its reply.
        Share,
    };
    // What a page field taking focus means.
    enum class Focus {
        // The page's own keyboard, as without the chat screen.
        Page,
        // Nothing comes up: the chat view is showing, and the field keeps focus for later.
        Hold,
        // The compose keyboard for it.
        Compose,
        // Nothing yet, with the chat screen off and a GamePad there: the chat box asks for the chat
        // screen from its own focus, in the same turn. settle() says what comes after that turn.
        Wait,
    };
    // Compose asked the page to focus its box and gives up after this long with no focus.
    static constexpr double kFocusWaitMs = 1500;
    // A refusal's text from the page, cut to kNoticeMost bytes, shows above the Send bar wrapped to
    // at most kNoticeRows rows of kNoticeWidth pixels, kNoticePitch apart inside kNoticePad.
    static constexpr size_t kNoticeMost = 400;
    static constexpr size_t kNoticeRows = 4;
    static constexpr double kNoticeWidth = ChatLayout::kSendBar.width - 24;
    static constexpr int kNoticePitch = 20;
    static constexpr int kNoticePad = 6;
    // The page's chat connection notices, word for word as patch_chat_messages.py sends them. Typing
    // keeps the lost one up, and the connected one goes by itself after kConnectedNoticeMs.
    static constexpr const char* kLostNotice = "Chat connection lost. Reconnecting...";
    static constexpr const char* kConnectedNotice = "Chat is connected again.";
    static constexpr double kConnectedNoticeMs = 5000;
    // A loop that took longer than this many 60 Hz frames scrolls the grid this many, so a stall
    // doesn't jump.
    static constexpr double kStickMostFrames = 30;
    // The left stick's dead zone, and the pixels per 60 Hz frame it scrolls the chat at full tilt.
    static constexpr double kStickDead = 0.2;
    static constexpr double kStickPixels = 14;
    // The scroll bar's fade draws again at this many steps from hidden to shown.
    static constexpr int kBarSteps = 8;

    explicit GamePadChat(bool on, bool share = false)
        : m_on(on)
        , m_share(share)
    {
    }

    // TWITCH_GAMEPAD_CHAT=0 makes one that's off, and the page never gets wiiu.chat.
    bool on() const { return m_on; }
    // The same switch that enables the page's community bridge.
    bool shareOn() const { return m_share; }
    Mode mode() const { return m_mode; }
    // Whether the GamePad shows the page, as it does with the chat screen off.
    bool mirror() const { return m_mode == Mode::Off; }
    // Whether the screensaver waits: the keys are up.
    bool holdsIdle() const { return m_mode == Mode::Compose; }
    // Goes up with everything the screen shows, the log's lines included.
    uint32_t changes() const { return m_changes + m_log.changes() + m_scroll.changes(); }
    // Whether the GamePad's picture is behind this: shown says whether the chat screen is up there
    // now, drawn and drawnMode are changes() and mode() at its last draw. With the mirror on, only a
    // chat screen that still has to come down counts, since lines that come in then aren't drawn.
    bool drawOwed(bool shown, uint32_t drawn, Mode drawnMode) const
    {
        if (mirror())
            return shown;
        return !shown || changes() != drawn || m_mode != drawnMode;
    }
    const ChatInfo& info() const { return m_info; }
    // The header's last drawn layout, so touches follow the icon's measured position.
    const ChatLayout::Header& header() const { return m_header; }
    void setHeader(const ChatLayout::Header& header) { m_header = header; }
    const std::string& draft() const { return m_draft; }
    ChatLog& log() { return m_log; }
    const ChatLog& log() const { return m_log; }
    const ChatScroll& scroll() const { return m_scroll; }
    const EmotePicker& picker() const { return m_picker; }
    EmotePicker& picker() { return m_picker; }
    // Whether the grid shows in place of the compose box.
    bool grid() const { return m_mode == Mode::Compose && m_picker.open(); }
    // Whether the screen has a place for the stream's video, and where: the slot on the top in the
    // chat view and over the compose box, so it doesn't move when the keys come up, and a small
    // one in the tab bar while the grid covers the slot.
    bool videoSlot() const { return m_mode != Mode::Off; }
    ChatRect videoRect() const { return grid() ? EmoteLayout::kVideo : ChatLayout::kPreview; }
    // The text a Do::Paste puts in.
    const std::string& paste() const { return m_paste; }
    // Goes up when Recent changes, for the app to write it out.
    uint32_t recentChanges() const { return m_recentChanges; }
    // Goes up when the draft went with the channel, for the app to empty the page's box.
    uint32_t draftClears() const { return m_draftClears; }
    // Why Twitch refused the last message, from the page, until a tap on it, the next typing, a
    // message that went, another channel or the chat screen going.
    const std::string& notice() const { return m_notice; }
    // The notice in rows as it shows, and where it shows.
    const std::vector<std::string>& noticeRows() const { return m_noticeRows; }
    ChatRect noticeRect() const
    {
        int height = static_cast<int>(m_noticeRows.size()) * kNoticePitch + 2 * kNoticePad;
        return { ChatLayout::kSendBar.x, ChatLayout::kSendBar.y - 4 - height, ChatLayout::kSendBar.width, height };
    }
    // The page's refusal text, cut to kNoticeMost at a character's start and wrapped with measure in
    // ChatFont::Regular. Empty text takes the notice away. False when the chat screen is off, since
    // nothing draws it there.
    bool setNotice(const std::string& text, const ChatMeasure& measure)
    {
        size_t end = std::min(text.size(), kNoticeMost);
        while (end < text.size() && end > 0 && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80)
            --end;
        std::string cut = cleanChatText(text.substr(0, end));
        if (m_mode == Mode::Off && !cut.empty())
            return false;
        m_notice = cut;
        m_noticeRows = wrapNotice(cut, measure);
        m_noticeAt = m_now;
        ++m_changes;
        return true;
    }
    // An emote that didn't fit in the message, until the next touch or typing.
    bool tooLong() const { return m_tooLong; }
    // The scroll bar's look at the last frame(): 0 hidden to 1 shown, and whether it's fading.
    double scrollBarAlpha() const { return m_mode == Mode::Chat ? m_bar.alpha(m_now) : 0; }
    bool scrollBarFading() const { return scrollBarAlpha() > 0 && scrollBarAlpha() < 1; }
    // The pressed look's amount for a control at the last frame(), and whether it's moving.
    double pressAmount(ChatPressed::Target target, int index = 0) const { return m_press.amount(target, index, m_now); }
    bool pressAnimating() const { return m_press.animating(m_now); }
    const ChatPressed& press() const { return m_press; }
    // How far up the chat view can scroll.
    double scrollMost() const { return m_log.height() - (ChatLayout::kChatBottom - ChatLayout::kChatTop); }

    // The page's wiiu.chat.messages(), JSON from ChatBridge.h's script, laid out with measure.
    ChatAdded messages(const std::string& json, const ChatMeasure& measure)
    {
        std::vector<ChatLine> lines;
        parseChatMessages(json, lines);
        for (auto& line : lines)
            m_emoteCounts.seen += static_cast<unsigned>(line.emotes.size());
        ChatAdded added = addChatMessages(m_log, lines, ChatLayout::kChatWidth, measure);
        if (added.cleared)
            m_scroll.jump();
        m_scroll.added(static_cast<int>(added.lines), added.height, scrollMost());
        m_scroll.clamp(scrollMost());
        return added;
    }

    // The page's wiiu.chat.emotes(), JSON from ChatBridge.h's script. False when it didn't read.
    bool emotes(const std::string& json)
    {
        if (!m_picker.list(json))
            return false;
        ++m_changes;
        return true;
    }

    // The emotes in the messages so far.
    struct EmoteCounts {
        unsigned seen { 0 };
        bool operator!=(const EmoteCounts& o) const { return seen != o.seen; }
    };
    const EmoteCounts& emoteCounts() const { return m_emoteCounts; }

    // An emote picture came in: the lines that hold an emote whose picture changed are laid out
    // again with measure, the scroll range follows, and the screen draws again. The lines
    // that were stored when the chip was all there was can wrap differently with the picture.
    size_t imagesArrived(const ChatMeasure& measure)
    {
        size_t redone = relayoutChatLog(m_log, ChatLayout::kChatWidth, measure);
        if (redone)
            m_scroll.clamp(scrollMost());
        ++m_changes;
        return redone;
    }

    // The page's wiiu.chat.start(). True when the chat screen is up, which it isn't with no GamePad.
    // The page calls it from the chat box's focus, before or after the app hears of that focus, so
    // the field focused then is the chat box.
    bool start(bool gamePad)
    {
        if (!m_on)
            return false;
        if (m_focusTurn)
            m_chatField = true;
        else
            m_started = true;
        if (!gamePad)
            return false;
        if (m_mode == Mode::Off)
            to(Mode::Chat);
        return true;
    }

    // The page's wiiu.chat.update(), JSON or "null". null means the page left the channel, which
    // takes the chat screen down.
    Do update(const std::string& json)
    {
        if (json == "null") {
            m_info = { };
            ++m_changes;
            clearDraft();
            return leave();
        }
        std::string before = m_info.login;
        if (ChatInfo::parse(json, m_info))
            ++m_changes;
        // Another channel's chat starts over, with no draft and the keys down. The last channel
        // is kept across a null, so the next one is another channel even then.
        bool another = !m_login.empty() && m_info.login != m_login && (!m_info.login.empty() || !before.empty());
        if (!m_info.login.empty())
            m_login = m_info.login;
        if (another) {
            m_log.clear();
            m_scroll.jump();
            m_picker.channelLeft();
            dropNotice();
            if (!before.empty()) {
                clearDraft();
                if (m_mode == Mode::Compose) {
                    to(Mode::Chat);
                    return Do::HideKeyboard;
                }
            }
        }
        return Do::Nothing;
    }

    // The page loads again or another one loads: its chat box is gone, so the draft, the chat
    // screen and the channel's emotes go too.
    Do pageLoading()
    {
        m_chatField = false;
        // The chat connection starts over with the page, so the lines of the last one go.
        m_log.clear();
        m_scroll.jump();
        m_login.clear();
        m_picker.channelLeft();
        clearDraft();
        return m_mode == Mode::Off ? Do::Nothing : leave();
    }

    // A tap on the back button or the video, the GamePad going, update(null): the mirror again. Only update(null) and
    // pageLoading() take the draft with it.
    Do leave()
    {
        bool keys = m_mode == Mode::Compose;
        to(Mode::Off);
        return keys ? Do::HideKeyboard : Do::Nothing;
    }

    // A touch that went down at x, y on the GamePad, with the keys up only for one above them.
    // fieldFocused says whether the page has a text field with focus. Back, the video, the picture,
    // Share and the Send bar act on the lift, and only when the finger is still on them.
    Do tap(int x, int y, bool fieldFocused)
    {
        using namespace ChatLayout;
        pressDown(x, y);
        m_pending = Pending::None;
        if (m_mode == Mode::Chat) {
            if (kBack.contains(x, y) || kPreview.contains(x, y))
                return hold(Pending::Leave, kBack.contains(x, y) ? kBack : kPreview, fieldFocused);
            if (kAvatarTouch.contains(x, y))
                return hold(Pending::Channel, kAvatarTouch, fieldFocused);
            if (m_share && m_header.shareTouch.contains(x, y))
                return hold(Pending::Share, m_header.shareTouch, fieldFocused);
            if (kSendBar.contains(x, y))
                return hold(Pending::Compose, kSendBar, fieldFocused);
            if (!m_notice.empty() && noticeRect().contains(x, y)) {
                dropNotice();
                return Do::Nothing;
            }
            if (y >= kChatTop && y < kChatBottom) {
                m_onPill = m_scroll.pill() && kPill.contains(x, y);
                m_scroll.touchDown(y);
            }
        }
        if (m_mode == Mode::Compose) {
            m_tooLong = false;
            if (m_picker.open())
                return gridTouch(m_picker.touchDown(x, y));
            if (kEmotes.contains(x, y))
                showGrid(true);
        }
        return Do::Nothing;
    }

    // B on the GamePad. In the chat view it goes back to the stream, as the back button does. In
    // Compose it closes the emote grid, and with the text showing and nothing typed it takes the
    // keys down like the back arrow key; typed text stays for the keys' own B to delete.
    Do pressB()
    {
        if (m_mode == Mode::Chat)
            return leave();
        if (m_mode != Mode::Compose)
            return Do::Nothing;
        if (m_picker.open()) {
            showGrid(false);
            return Do::Nothing;
        }
        if (!m_draft.empty())
            return Do::Nothing;
        return released();
    }

    // Once a loop, the left stick's y from -1 to 1, up positive, at nowMs. In the chat view it
    // scrolls the lines, up toward older ones, and then true: the stick is the chat's and not the
    // page's.
    bool stickScroll(double y, double nowMs)
    {
        if (m_mode != Mode::Chat) {
            m_scrollAt = -1;
            return false;
        }
        double frames = m_scrollAt < 0 ? 0 : std::min(std::max((nowMs - m_scrollAt) / (1000.0 / 60), 0.0), kStickMostFrames);
        m_scrollAt = nowMs;
        double deflection = std::fabs(y) <= kStickDead ? 0 : (std::fabs(y) - kStickDead) / (1 - kStickDead) * (y < 0 ? -1 : 1);
        if (deflection == 0)
            return true;
        double before = m_scroll.offset();
        m_scroll.scrollBy(deflection * kStickPixels * frames, scrollMost());
        if (m_scroll.offset() != before)
            m_bar.wake(nowMs);
        return true;
    }

    // Minus while composing swaps the text and the grid.
    void pressMinus()
    {
        if (m_mode == Mode::Compose)
            showGrid(!m_picker.open());
    }

    // The finger that went down moved to x, y. Off the control it went down on, the lift does
    // nothing.
    void drag(int x, int y)
    {
        if (m_pending != Pending::None && !m_pendingArea.contains(x, y))
            m_pending = Pending::None;
        if (m_mode == Mode::Chat) {
            m_scroll.touchMove(y, scrollMost());
            if (m_scroll.dragging())
                m_bar.wake(m_now);
        } else if (grid())
            gridTouch(m_picker.touchMove(x, y));
        pressDrag(x, y);
    }

    // The finger came up. A tap on the pill goes back to the newest line, one on a tile pastes it,
    // and one on Back, the video, the picture or the Send bar does what that control does.
    Do lift()
    {
        pressUp();
        if (grid())
            return gridTouch(m_picker.touchUp());
        Pending pending = std::exchange(m_pending, Pending::None);
        if (m_mode == Mode::Chat) {
            switch (pending) {
            case Pending::None:
                break;
            case Pending::Leave:
                return leave();
            case Pending::Channel:
                return Do::OpenChannel;
            case Pending::Share:
                return Do::Share;
            case Pending::Compose:
                return compose(m_pendingFocused);
            }
        }
        bool dragged = m_scroll.dragging();
        bool tap = m_scroll.down() && m_scroll.touchUp();
        if (tap && m_onPill)
            m_scroll.jump();
        if (dragged || (tap && m_onPill))
            m_bar.wake(m_now);
        m_onPill = false;
        return Do::Nothing;
    }

    // The app's script clicked the player's button. No reply leaves the chat view and draft up.
    bool shareClicked(bool clicked)
    {
        if (!m_share || m_mode != Mode::Chat || !clicked)
            return false;
        leave();
        return true;
    }

    // A on the GamePad in the chat view opens the keys, as the Send bar does.
    Do pressA(bool fieldFocused)
    {
        return m_mode == Mode::Chat ? compose(fieldFocused) : Do::Nothing;
    }

    // A page field took focus. gamePad says whether the GamePad is there. With no GamePad the
    // page's keyboard comes up at once, as it always did.
    Focus fieldFocused(bool gamePad)
    {
        m_chatField = std::exchange(m_started, false);
        m_focusTurn = true;
        if (m_mode == Mode::Off) {
            if (!m_on || !gamePad)
                return Focus::Page;
            m_settling = true;
            return Focus::Wait;
        }
        if (m_mode == Mode::Compose && m_waitingFocus) {
            m_waitingFocus = false;
            m_chatField = true;
            return Focus::Compose;
        }
        return Focus::Hold;
    }

    // After the turn a Wait came in: Page when nothing asked for the chat screen in it, so the
    // page's keyboard comes up for that field after all. Hold when the chat screen came up, and
    // when nothing waited.
    Focus settle()
    {
        m_started = false;
        m_focusTurn = false;
        if (!std::exchange(m_settling, false))
            return Focus::Hold;
        return m_mode == Mode::Off ? Focus::Page : Focus::Hold;
    }

    // The page field that had focus lost it.
    void blurred()
    {
        m_chatField = false;
        m_settling = false;
        m_started = false;
        m_focusTurn = false;
    }

    // Whether the page field with focus is the chat box.
    bool chatField() const { return m_chatField; }

    // A tap or A on the page field that kept focus, with the chat screen off. True when that field
    // is the chat box and the chat screen came up for it, in place of the page's keyboard.
    bool reopen(bool gamePad)
    {
        if (!m_on || !gamePad || m_mode != Mode::Off || !m_chatField)
            return false;
        to(Mode::Chat);
        return true;
    }

    // The keys closed: Send (sent true), the back arrow key, or taken down. The draft stays: after a send
    // until the page says the message went, so a refused one is still there. Either way the chat view stays.
    void closed(bool sent)
    {
        if (sent)
            m_sending = m_draft;
        if (m_mode == Mode::Compose)
            to(Mode::Chat);
        else
            ++m_changes;
    }

    // The page's answer to a send, where an empty text is the message going. The draft empties then if
    // it's still the text that was sent.
    void sendAnswered(const std::string& text)
    {
        if (!text.empty() || m_sending.empty())
            return;
        if (m_draft == m_sending) {
            m_draft.clear();
            ++m_changes;
        }
        m_sending.clear();
    }

    // The text in the keys as it's typed. Only while they're up, so text a closed keyboard still
    // hands out doesn't bring a cleared draft back.
    void typed(const std::string& text)
    {
        if (m_mode != Mode::Compose || text == m_draft)
            return;
        m_draft = text;
        m_tooLong = false;
        if (m_notice != kLostNotice)
            dropNotice();
        ++m_changes;
    }

    // The HOME menu coming up takes the keys down and keeps the draft. They stay down after it.
    Do released()
    {
        if (m_mode != Mode::Compose)
            return Do::Nothing;
        to(Mode::Chat);
        return Do::HideKeyboard;
    }

    // Back from the HOME menu: the screen gets drawn again.
    void acquired() { ++m_changes; }

    // The GamePad went away: the screen it was on goes with it.
    Do gamePadGone() { return m_mode == Mode::Off ? Do::Nothing : leave(); }

    // Once a loop: a Compose that asked the page for focus and never got it goes back to the chat view.
    // It also moves the scroll bar's fade on, and a step of it draws again.
    void frame(double nowMs, std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now())
    {
        m_now = nowMs;
        if (m_scroll.dragging())
            m_bar.wake(nowMs);
        int step = static_cast<int>(std::lround(scrollBarAlpha() * kBarSteps));
        if (step != m_barStep) {
            m_barStep = step;
            ++m_changes;
        }
        if (m_press.step(nowMs) != m_pressStep) {
            m_pressStep = m_press.step(nowMs);
            ++m_changes;
        }
        if (m_mode == Mode::Compose && m_waitingFocus && nowMs - m_askedAt > kFocusWaitMs)
            to(Mode::Chat);
        if (m_notice == kConnectedNotice && nowMs - m_noticeAt > kConnectedNoticeMs)
            dropNotice();
        // The uptime on the info card is read when it's drawn, so a quiet chat needs a draw each
        // time it reaches a new second.
        if (m_clock && m_mode == Mode::Chat && m_info.live) {
            long shown = m_info.elapsed(at);
            if (shown > 0 && shown != m_clockShown) {
                m_clockShown = shown;
                ++m_clockTicks;
                ++m_changes;
            }
        }
    }

    // Whether frame() draws again each second the uptime moves, and how many times it has.
    void setClock(bool on) { m_clock = on; }
    uint32_t clockTicks() const { return m_clockTicks; }

    // Once a loop, the right stick's y from -1 to 1, up positive, at nowMs. It scrolls the grid
    // while the grid shows, and then true: the stick is the grid's and not the page's.
    bool stick(double y, double nowMs)
    {
        if (!grid()) {
            m_stickAt = -1;
            m_picker.stickReleased();
            return false;
        }
        double frames = m_stickAt < 0 ? 0 : std::min(std::max((nowMs - m_stickAt) / (1000.0 / 60), 0.0), kStickMostFrames);
        m_stickAt = nowMs;
        if (m_picker.stick(y, frames))
            ++m_changes;
        return true;
    }

private:
    enum class Pending {
        None,
        Leave,
        Channel,
        Share,
        Compose,
    };

    void dropNotice()
    {
        if (m_notice.empty())
            return;
        m_notice.clear();
        m_noticeRows.clear();
        ++m_changes;
    }

    // text in rows of kNoticeWidth, broken after a space where one fits, the last of kNoticeRows
    // ending in "..." when there's more.
    static std::vector<std::string> wrapNotice(const std::string& text, const ChatMeasure& measure)
    {
        std::vector<std::string> rows;
        size_t from = 0;
        while (from < text.size() && rows.size() < kNoticeRows) {
            size_t fits = from;
            size_t space = std::string::npos;
            for (size_t at = from; at < text.size();) {
                size_t next = at + 1;
                while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xc0) == 0x80)
                    ++next;
                if (measure(text.data() + from, next - from, ChatFont::Regular) > kNoticeWidth && fits > from)
                    break;
                if (text[at] == ' ')
                    space = next;
                fits = next;
                at = next;
            }
            size_t cut = fits < text.size() && space != std::string::npos ? space : fits;
            rows.push_back(text.substr(from, cut - from));
            from = cut;
        }
        if (from < text.size() && !rows.empty())
            rows.back() += "...";
        return rows;
    }

    void clearDraft()
    {
        m_draft.clear();
        m_sending.clear();
        m_tooLong = false;
        ++m_draftClears;
        ++m_changes;
    }

    void showGrid(bool open)
    {
        if (open)
            m_picker.show();
        else
            m_picker.hide();
        ++m_changes;
    }

    // A pick pastes the name if it fits, puts it first in Recent and goes back to the text.
    Do gridTouch(EmotePicker::Touch touch)
    {
        switch (touch) {
        case EmotePicker::Touch::Nothing:
            return Do::Nothing;
        case EmotePicker::Touch::Changed:
            ++m_changes;
            return Do::Nothing;
        case EmotePicker::Touch::Close:
            showGrid(false);
            return Do::Nothing;
        case EmotePicker::Touch::Picked:
            break;
        }
        const Emote& emote = m_picker.picked();
        m_paste = emotePaste(m_draft, emote.name);
        if (m_paste.empty()) {
            m_tooLong = true;
            ++m_changes;
            return Do::Nothing;
        }
        // The keys hand the new text back within a frame; until then the draft has it already.
        m_draft += m_paste;
        m_picker.recent().add(emote.id, emote.name);
        ++m_recentChanges;
        showGrid(false);
        return Do::Paste;
    }

    // A touch on a control that acts on the lift.
    Do hold(Pending pending, const ChatRect& area, bool fieldFocused)
    {
        m_pending = pending;
        m_pendingArea = area;
        m_pendingFocused = fieldFocused;
        return Do::Nothing;
    }

    Do compose(bool fieldFocused)
    {
        to(Mode::Compose);
        if (fieldFocused)
            return Do::ShowKeyboard;
        m_waitingFocus = true;
        m_askedAt = m_now;
        return Do::FocusPageBox;
    }

    // The look for the control under a new touch: the Pill only while it shows, the tabs, ABC and tiles only on the grid.
    void pressDown(int x, int y)
    {
        using namespace ChatLayout;
        using Target = ChatPressed::Target;
        Target target = Target::None;
        int index = 0;
        ChatRect area { 0, 0, 0, 0 };
        if (m_mode == Mode::Chat) {
            if (kBack.contains(x, y)) {
                target = Target::Back;
                area = kBack;
            } else if (kAvatarTouch.contains(x, y)) {
                target = Target::Avatar;
                area = kAvatarTouch;
            } else if (m_share && m_header.shareTouch.contains(x, y)) {
                target = Target::Share;
                area = m_header.shareTouch;
            } else if (kSendBar.contains(x, y)) {
                target = Target::SendBar;
                area = kSendBar;
            } else if (m_scroll.pill() && kPill.contains(x, y)) {
                target = Target::Pill;
                area = kPill;
            }
        } else if (m_mode == Mode::Compose) {
            if (!m_picker.open()) {
                if (kEmotes.contains(x, y)) {
                    target = Target::Emotes;
                    area = kEmotes;
                }
            } else if (EmoteLayout::kAbc.contains(x, y)) {
                target = Target::Abc;
                area = EmoteLayout::kAbc;
            } else {
                for (int t = 0; t < EmotePicker::kTabCount && target == Target::None; ++t) {
                    if (EmoteLayout::kTabs[t].contains(x, y)) {
                        target = Target::Tab;
                        index = t;
                        area = EmoteLayout::kTabs[t];
                    }
                }
                int tile = target == Target::None ? m_picker.tileAt(x, y) : -1;
                if (tile >= 0) {
                    target = Target::Tile;
                    index = tile;
                }
            }
        }
        m_press.down(target, index, area, m_now);
        ++m_changes;
    }

    // The finger moved: off its control, or into a scroll, the look goes.
    void pressDrag(int x, int y)
    {
        if (!m_press.held())
            return;
        bool inside = m_press.target() == ChatPressed::Target::Tile ? m_picker.tileAt(x, y) == m_press.index() : m_press.area().contains(x, y);
        if (!inside || m_scroll.dragging() || m_picker.dragging())
            pressUp();
    }

    void pressUp()
    {
        if (m_press.held()) {
            m_press.up(m_now);
            ++m_changes;
        }
    }

    void to(Mode mode)
    {
        pressUp();
        m_pending = Pending::None;
        m_waitingFocus = false;
        m_picker.reset();
        m_tooLong = false;
        if (mode == Mode::Off) {
            dropNotice();
            m_scroll.touchUp();
            m_scroll.jump();
        }
        if (mode != m_mode)
            ++m_changes;
        m_mode = mode;
    }

    bool m_on;
    bool m_share;
    Mode m_mode { Mode::Off };
    // The control a touch went down on that acts on the lift, its area and the field's focus then.
    Pending m_pending { Pending::None };
    ChatRect m_pendingArea { 0, 0, 0, 0 };
    bool m_pendingFocused { false };
    ChatInfo m_info;
    ChatLayout::Header m_header;
    // The login of the last channel an update named, which a null doesn't take.
    std::string m_login;
    std::string m_draft;
    std::string m_sending;
    std::string m_notice;
    std::vector<std::string> m_noticeRows;
    double m_noticeAt { 0 };
    ChatLog m_log;
    ChatScroll m_scroll;
    ChatScrollFade m_bar;
    EmoteCounts m_emoteCounts;
    int m_barStep { 0 };
    ChatPressed m_press;
    uint32_t m_pressStep { 0 };
    bool m_clock { true };
    long m_clockShown { -1 };
    uint32_t m_clockTicks { 0 };
    bool m_onPill { false };
    EmotePicker m_picker;
    std::string m_paste;
    uint32_t m_recentChanges { 0 };
    uint32_t m_draftClears { 0 };
    double m_stickAt { -1 };
    double m_scrollAt { -1 };
    bool m_tooLong { false };
    uint32_t m_changes { 0 };
    bool m_waitingFocus { false };
    // A start() with no field focus heard yet, a field focus in this turn, one waiting for settle(),
    // and whether the focused field is the chat box.
    bool m_started { false };
    bool m_focusTurn { false };
    bool m_settling { false };
    bool m_chatField { false };
    double m_askedAt { 0 };
    double m_now { 0 };
};

inline bool ChatInfo::parse(const std::string& s, ChatInfo& info)
{
    using namespace ChatJSON;
    ChatInfo out;
    size_t i = 0;
    skipSpace(s, i);
    if (i >= s.size() || s[i] != '{')
        return false;
    ++i;
    while (true) {
        skipSpace(s, i);
        if (i < s.size() && s[i] == '}')
            break;
        std::string key;
        if (!string(s, i, key))
            return false;
        skipSpace(s, i);
        if (i >= s.size() || s[i] != ':')
            return false;
        ++i;
        skipSpace(s, i);
        if (i >= s.size())
            return false;
        if (s[i] == '"') {
            std::string value;
            if (!string(s, i, value))
                return false;
            if (key == "channel")
                out.channel = value;
            else if (key == "login")
                out.login = value;
            else if (key == "game")
                out.game = value;
            else if (key == "title")
                out.title = value;
            else if (key == "avatar")
                out.avatar = value;
        } else if (s[i] == '[') {
            ++i;
            while (true) {
                skipSpace(s, i);
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    break;
                }
                if (s[i] == '"') {
                    std::string tag;
                    if (!string(s, i, tag))
                        return false;
                    if (key == "tags")
                        out.tags.push_back(tag);
                } else if (!skipValue(s, i))
                    return false;
                skipSpace(s, i);
                if (i < s.size() && s[i] == ',')
                    ++i;
            }
        } else if (!s.compare(i, 4, "true") || !s.compare(i, 5, "false")) {
            bool value = s[i] == 't';
            i += value ? 4 : 5;
            if (key == "live")
                out.live = value;
        } else if (s[i] == '-' || (s[i] >= '0' && s[i] <= '9')) {
            bool negative = s[i] == '-';
            long value = 0;
            for (i += negative; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i)
                value = value < 100000000 ? value * 10 + (s[i] - '0') : value;
            if (key == "viewers")
                out.viewers = negative ? -1 : value;
            else if (key == "uptime")
                out.uptime = negative ? -1 : value;
        } else if (!skipValue(s, i))
            return false;
        skipSpace(s, i);
        if (i < s.size() && s[i] == ',')
            ++i;
        else if (i >= s.size() || s[i] != '}')
            return false;
    }
    info = std::move(out);
    return true;
}

} // namespace TwitchTV
