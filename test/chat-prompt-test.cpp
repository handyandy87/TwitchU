// What the TV's chat box shows while the GamePad has chat, with a fake page that hears the events
// and a fake compose source for each way the chat screen or a compose starts or ends.
//
//   make chat-test

#include "ChatPrompt.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace TwitchTV;
using Mode = GamePadChat::Mode;

cairo_surface_t* TwitchTV::EmoteImages::get(const std::string&) { return nullptr; }

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++failures;
}

static const char* const kInfo = R"({"channel":"LanternLight","login":"lanternlight","game":"Hollow Lantern","tags":[],"viewers":42,"live":true})";
static const char* const kOther = R"({"channel":"Other","login":"other","game":"Hollow Lantern","tags":[],"viewers":7,"live":true})";

// The page's side: what the box shows after the events the app sent.
struct FakePage {
    bool pad { false };
    bool owned { false };
    int events { 0 };
    int ownerEvents { 0 };
    const char* placeholder() const { return ChatPrompt::text(pad); }
    bool caret() const { return !pad && !owned; }
};

struct Rig {
    GamePadChat chat { true };
    ChatPrompt prompt;
    FakePage page;

    Rig()
    {
        chat.update(kInfo);
    }
    // One pass of EngineThread's chatFrame.
    void frame()
    {
        if (prompt.changed(chat)) {
            ++page.events;
            page.pad = ChatPrompt::padComposing(chat);
        }
        if (prompt.ownerChanged(chat)) {
            ++page.ownerEvents;
            page.owned = ChatPrompt::padOwns(chat);
        }
    }
    // The GamePad's compose: a field focus on the chat screen, then the Send bar.
    void padCompose()
    {
        chat.start(true);
        chat.fieldFocused(true);
        chat.settle();
        chat.pressA(true);
        frame();
    }
};

int main()
{
    check(std::string(ChatPrompt::text(false)) == "Start chatting!", "rest text");
    check(std::string(ChatPrompt::text(true)) == "Chatting using GamePad", "pad text");
    check(ChatPrompt::script(true).find("wiiuchatpad") != std::string::npos
            && ChatPrompt::script(true).find("detail:true") != std::string::npos
            && ChatPrompt::script(false).find("detail:false") != std::string::npos,
        "the event names the state");
    check(ChatPrompt::script(true).find("window.sstChatPad=true") != std::string::npos
            && ChatPrompt::ownerScript(true).find("window.sstChatOwned=true") != std::string::npos
            && ChatPrompt::ownerScript(true).find("'wiiuchatowner',{detail:true}") != std::string::npos
            && ChatPrompt::ownerScript(false).find("window.sstChatOwned=false") != std::string::npos
            && ChatPrompt::ownerScript(false).find("detail:false") != std::string::npos,
        "the owner event names the state and both scripts leave it for a later box");
    check(std::string(ChatPrompt::owner(true)) == "the GamePad" && std::string(ChatPrompt::owner(false)) == "the TV",
        "the log's owner words");
    {
        Rig rig;
        rig.frame();
        check(!rig.page.pad && rig.page.caret() && rig.page.events == 0, "at rest: Start chatting!, caret, no event");
        check(rig.page.ownerEvents == 1 && !rig.page.owned, "the first loop says the TV owns the box");
        rig.frame();
        check(rig.page.ownerEvents == 1, "the owner goes once, not once a loop");
        rig.prompt.resendOwner();
        rig.frame();
        check(rig.page.ownerEvents == 2 && !rig.page.owned, "a page load says the owner again");
        // The chat screen up, keys not asked yet: the GamePad owns the box already.
        rig.chat.start(true);
        rig.frame();
        check(rig.chat.mode() == Mode::Chat && rig.page.owned && !rig.page.caret() && !rig.page.pad
                && std::string(rig.page.placeholder()) == "Start chatting!",
            "GamePad chat screen: owned, no caret, still Start chatting!");
        rig.padCompose();
        check(rig.chat.mode() == Mode::Compose && rig.page.pad && !rig.page.caret()
                && std::string(rig.page.placeholder()) == "Chatting using GamePad",
            "GamePad compose open: Chatting using GamePad, no caret");
        rig.frame();
        check(rig.page.events == 1, "one event, not one a frame");
        rig.chat.closed(true);
        rig.frame();
        check(!rig.page.pad && rig.page.owned && !rig.page.caret() && std::string(rig.page.placeholder()) == "Start chatting!",
            "sent: back to Start chatting!, the GamePad still owns the box");
        rig.padCompose();
        rig.chat.pressB();
        rig.frame();
        check(!rig.page.pad && rig.page.events == 4, "B: back to rest, two opens and two closes");
        check(rig.page.ownerEvents == 3, "the owner changed once through all of that");
    }
    {
        // A Wii Remote click or a TV key press focuses the box with no GamePad: the page's own keyboard.
        Rig rig;
        rig.chat.start(false);
        auto focus = rig.chat.fieldFocused(false);
        rig.chat.settle();
        rig.frame();
        check(focus == GamePadChat::Focus::Page && rig.chat.mode() == Mode::Off, "no GamePad: the page's keyboard, chat screen off");
        check(!rig.page.pad && rig.page.caret() && std::string(rig.page.placeholder()) == "Start chatting!" && rig.page.events == 0,
            "Wii Remote compose: caret and Start chatting!, no event");
        check(!rig.page.owned && rig.page.ownerEvents == 1, "Wii Remote compose: the TV owns the box");
        // A GamePad there but the pointer is a Wii Remote's on the TV: the chat box asks for the chat
        // screen only from the GamePad's own touch, so a field focus with the chat view only holds.
        rig.chat.blurred();
        check(rig.chat.reopen(false) == false && rig.chat.mode() == Mode::Off, "reopen without a GamePad does nothing");
        rig.frame();
        check(rig.page.events == 0, "still no event");
    }
    {
        Rig rig;
        rig.padCompose();
        check(rig.page.pad, "composing before a stream switch");
        auto what = rig.chat.update(kOther);
        rig.frame();
        check(what == GamePadChat::Do::HideKeyboard && rig.chat.mode() == Mode::Chat && !rig.page.pad && rig.page.owned && !rig.page.caret(),
            "stream switch: keys down, back to Start chatting!, still owned");
        rig.padCompose();
        rig.chat.update("null");
        rig.frame();
        check(rig.chat.mode() == Mode::Off && !rig.page.pad && !rig.page.owned && rig.page.caret(), "leaving the channel: back to rest, the TV owns it");
        rig.padCompose();
        rig.chat.pageLoading();
        rig.frame();
        check(!rig.page.pad && !rig.page.owned, "a page load: back to rest, the TV owns it");
    }
    {
        Rig rig;
        rig.padCompose();
        rig.chat.gamePadGone();
        rig.frame();
        check(rig.chat.mode() == Mode::Off && !rig.page.pad && !rig.page.owned && rig.page.caret(), "GamePad disconnect: back to Start chatting! with the caret");
    }
    {
        // Compose asked the page for focus and never got it: the wait gives up and the text goes back.
        Rig rig;
        rig.chat.start(true);
        rig.chat.fieldFocused(true);
        rig.chat.settle();
        rig.chat.pressA(false);
        rig.frame();
        check(rig.page.pad, "waiting for the box's focus already says Chatting using GamePad");
        rig.chat.frame(GamePadChat::kFocusWaitMs + 100);
        rig.frame();
        check(!rig.page.pad, "no focus came: back to Start chatting!");
        check(rig.page.owned == (rig.chat.mode() != Mode::Off), "no focus came: the owner follows the chat screen");
    }
    if (failures) {
        printf("%d failed\n", failures);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
