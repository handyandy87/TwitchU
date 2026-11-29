// The TV page's chat box and the page keyboard together: the real PageKeyboard, the engine's
// FieldTap and GamePadChat through ChatFieldKeys.h, with a stand-in screen, view and page. Every
// route that reaches a field (a tap, the touch mirror and the Wii Remote pointer, A, a page's own
// focus(), the tap on a field that kept focus) is driven for the chat box and for another field,
// with and without a GamePad.
//
//   make chat-test

#include "ChatFieldKeys.h"
#include "FieldTap.h"
#include "PageKeyboard.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace TwitchTV;
using Mode = GamePadChat::Mode;
using Do = GamePadChat::Do;

static int failures = 0;

static void check(bool ok, const char* name)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++failures;
}

namespace {

struct Field {
    std::string value;
    std::string placeholder;
    int maxLength { -1 };
    bool password { false };
    bool enterOnOk { false };
};

// What PageKeyboard asks of the screen. "show" is the page's full keyboard, "keys" the keys-only
// look the compose box asks for, "reopen" the page's keyboard again.
struct FakeScreen {
    enum class KeyboardAnswer { None, Ok, Cancel };
    struct KeyboardLook {
        std::string ok;
        bool keysOnly { false };
    };
    std::vector<std::string> calls;

    void showKeyboard(const std::string&, const std::string& hint, int, bool, bool) { calls.push_back("show:" + hint); }
    void showKeyboard(const std::string&, const std::string& hint, int, bool, bool, const KeyboardLook& look)
    {
        calls.push_back((look.keysOnly ? "keys:" : "look:") + hint);
    }
    bool reopenKeyboard(const std::string&, const std::string& hint, int, bool, bool, const char* why)
    {
        calls.push_back(std::string("reopen:") + why + ":" + hint);
        return true;
    }
    void hideKeyboard() { calls.push_back("hide"); }
    KeyboardAnswer keyboardAnswer(std::string&) { return KeyboardAnswer::None; }

    // How many times the page's own keyboard was asked for, in any form.
    int pageKeyboards() const
    {
        int n = 0;
        for (auto& call : calls)
            n += call.rfind("show:", 0) == 0 || call.rfind("reopen:", 0) == 0 || call.rfind("look:", 0) == 0;
        return n;
    }
};

struct FakeView {
    const Field* focused { nullptr };

    bool focusedTextField(Field& out)
    {
        if (!focused)
            return false;
        out = *focused;
        return true;
    }
    bool setTextFieldValue(const std::string&) { return focused; }
    bool enterForOk() { return true; }
    static bool okSendsEnter(bool, const std::string&) { return false; }
};

using Keyboard = Present::PageKeyboard<FakeScreen, FakeView, Field>;

// The app and the page in one: focus goes to a field the way WebCore reports it, and the chat box's
// onFocus calls wiiu.chat.start(). WebKit dispatches the focus events before it tells the chrome,
// so start() comes first; startAfter flips that to check the other order.
struct Rig {
    FakeScreen screen;
    FakeView view;
    Keyboard keyboard { screen, [](const std::string&) { } };
    GamePadChat chat { true };
    Biscotti::FieldTap tap;
    Field box { "", "Start chatting!" };
    Field search { "", "Search" };
    bool gamePad { true };
    bool startAfter { false };
    bool reopenOn { true };
    std::vector<std::string> keysOwed;

    void focus(const Field& field)
    {
        tap.focusChanged();
        view.focused = &field;
        bool isBox = &field == &box;
        if (isBox && !startAfter)
            start();
        if (chatFieldFocused(chat, keyboard, field, gamePad))
            keysOwed.push_back(field.placeholder);
        if (isBox && startAfter)
            start();
    }
    void start()
    {
        // what client.chatStart does
        chat.start(gamePad);
    }
    void blur()
    {
        tap.focusChanged();
        view.focused = nullptr;
        keyboard.blurred();
        chat.blurred();
    }
    // The end of the turn: after input and after Biscotti::iterate.
    void settle() { chatFieldSettle<Field>(chat, keyboard, view); }

    // A tap, a touch on the GamePad's mirror or a Wii Remote click: Pointer::Down and Up on field.
    // It focuses the field when it doesn't have focus, and reports a tap on one that does.
    ChatFieldTap pointerOn(const Field& field)
    {
        tap.down(reinterpret_cast<uintptr_t>(view.focused));
        if (view.focused != &field)
            focus(field);
        ChatFieldTap result = ChatFieldTap::Nothing;
        if (tap.up(reinterpret_cast<uintptr_t>(view.focused), true) && reopenOn)
            result = chatFieldTapped(chat, keyboard, *view.focused, gamePad);
        settle();
        return result;
    }
    // A on the GamePad with the chat screen off: the app's own A path, then the page's Enter, which
    // the page's focus navigation turns into a focus on the field with the page's focus ring.
    ChatFieldTap pressA(const Field& ring)
    {
        ChatFieldTap result = chatFieldPressA(chat, keyboard, view, gamePad);
        if (result == ChatFieldTap::Nothing && view.focused != &ring)
            focus(ring);
        settle();
        return result;
    }
    // The page's own focus() from a script, in the engine's turn.
    void scriptFocus(const Field& field)
    {
        focus(field);
        settle();
    }
    // Back to stream: the mirror, and the app blurs the box.
    void backToStream()
    {
        chat.leave();
        blur();
    }
};

} // namespace

int main()
{
    {
        Rig rig;
        check(rig.pointerOn(rig.box) == ChatFieldTap::Nothing && rig.chat.mode() == Mode::Chat, "a tap on the TV's chat box brings the chat screen");
        check(rig.screen.pageKeyboards() == 0, "and no page keyboard");
        check(rig.pointerOn(rig.box) == ChatFieldTap::Nothing && rig.screen.pageKeyboards() == 0, "a tap on it with the chat screen up brings nothing");
        rig.backToStream();
        check(rig.chat.mirror(), "Back to stream gives the mirror back");

        rig.startAfter = true;
        check(rig.pointerOn(rig.box) == ChatFieldTap::Nothing && rig.chat.mode() == Mode::Chat && rig.screen.pageKeyboards() == 0,
            "with the focus heard before start(), still the chat screen and no page keyboard");
        rig.backToStream();
        rig.startAfter = false;

        check(rig.pressA(rig.box) == ChatFieldTap::Nothing && rig.chat.mode() == Mode::Chat && rig.screen.pageKeyboards() == 0,
            "A with the page's focus ring on the box brings the chat screen and no page keyboard");
        rig.backToStream();

        rig.scriptFocus(rig.box);
        check(rig.chat.mode() == Mode::Chat && rig.screen.pageKeyboards() == 0, "the page's own focus() on the box does the same");
    }
    {
        // The box kept focus while the chat screen went: the GamePad went away and came back.
        Rig rig;
        rig.pointerOn(rig.box);
        check(rig.chat.gamePadGone() == Do::Nothing && rig.chat.mirror() && rig.view.focused == &rig.box, "the GamePad going leaves the box focused");
        check(rig.pointerOn(rig.box) == ChatFieldTap::ChatScreen && rig.chat.mode() == Mode::Chat,
            "a tap on the still-focused box (KEYBOARD_REOPEN's route) brings the chat screen back");
        check(rig.screen.pageKeyboards() == 0, "and no page keyboard");
        rig.chat.gamePadGone();
        check(rig.pressA(rig.box) == ChatFieldTap::ChatScreen && rig.chat.mode() == Mode::Chat && rig.screen.pageKeyboards() == 0,
            "A on the still-focused box does the same");
        rig.chat.gamePadGone();
        rig.reopenOn = false;
        check(rig.pointerOn(rig.box) == ChatFieldTap::Nothing && rig.chat.mirror() && rig.screen.pageKeyboards() == 0,
            "with KEYBOARD_REOPEN=0 a tap on the still-focused box does nothing");
    }
    {
        // The chat view's Send bar opens the keys-only keyboard for the box, and only that.
        Rig rig;
        rig.pointerOn(rig.box);
        check(rig.chat.pressA(true) == Do::ShowKeyboard && rig.chat.mode() == Mode::Compose, "A in the chat view opens the compose keys");
        FakeScreen::KeyboardLook look;
        look.ok = "Send";
        look.keysOnly = true;
        check(rig.keyboard.ask(rig.view, 500, look) && rig.screen.calls.back() == "keys:Start chatting!", "they're the keys-only look");
        check(rig.screen.pageKeyboards() == 0, "and the page keyboard never came");
        rig.chat.closed(false);
        rig.blur();
        rig.keysOwed.clear();
        rig.chat.tap(ChatLayout::kSendBar.x + 4, ChatLayout::kSendBar.y + 4, false);
        check(rig.chat.lift() == Do::FocusPageBox, "a Send bar tap with the box blurred asks the page to focus it");
        rig.scriptFocus(rig.box);
        check(rig.keysOwed.size() == 1 && rig.keysOwed[0] == "Start chatting!" && rig.screen.pageKeyboards() == 0,
            "that focus owes the compose keys, and no page keyboard");
    }
    {
        // Every other field keeps the page's keyboard, a turn late with a GamePad there.
        Rig rig;
        rig.focus(rig.search);
        check(rig.screen.calls.empty(), "another field's focus waits for its turn");
        rig.settle();
        check(rig.screen.calls.size() == 1 && rig.screen.calls[0] == "show:Search" && rig.chat.mirror(), "then gets the page's keyboard");
        check(rig.pointerOn(rig.search) == ChatFieldTap::Keyboard && rig.screen.calls.back() == "reopen:tap:Search", "a tap on it reopens the page's keyboard");
        check(rig.pressA(rig.search) == ChatFieldTap::Keyboard && rig.screen.calls.back() == "reopen:A:Search", "and so does A");
        rig.blur();
        rig.pointerOn(rig.search);
        check(rig.screen.calls.back() == "show:Search" && rig.chat.mirror(), "a tap that focuses it brings the page's keyboard");
        rig.scriptFocus(rig.box);
        check(rig.chat.mode() == Mode::Chat && rig.screen.calls.back() == "show:Search", "moving to the box brings the chat screen and nothing more");
    }
    {
        // With no GamePad (a Pro Controller or Wii Remotes only) the box is a page field like any.
        Rig rig;
        rig.gamePad = false;
        rig.pointerOn(rig.box);
        check(rig.chat.mirror() && rig.screen.calls.size() == 1 && rig.screen.calls[0] == "show:Start chatting!",
            "a Wii Remote click on the box brings the page's keyboard at once");
        check(rig.pressA(rig.box) == ChatFieldTap::Keyboard && rig.screen.calls.back() == "reopen:A:Start chatting!", "A on it reopens it");
        check(rig.pointerOn(rig.box) == ChatFieldTap::Keyboard && rig.screen.calls.back() == "reopen:tap:Start chatting!", "and so does a click");
        rig.gamePad = true;
        check(rig.pointerOn(rig.box) == ChatFieldTap::ChatScreen && rig.chat.mode() == Mode::Chat, "once a GamePad is there a tap on it brings the chat screen");
    }
    {
        // TWITCH_GAMEPAD_CHAT=0: the page never gets wiiu.chat, and the box has the page's keyboard.
        Rig rig;
        rig.chat = GamePadChat(false);
        rig.pointerOn(rig.box);
        check(rig.chat.mirror() && rig.screen.calls.size() == 1 && rig.screen.calls[0] == "show:Start chatting!", "with the chat screen off the box gets the page's keyboard");
    }
    printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
