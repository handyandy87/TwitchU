// What the TV's chat box shows while the GamePad has chat. Two states go to the page, each on its
// own event on window:
// - "wiiuchatowner": the GamePad owns the box from the moment its chat screen is up (Chat or
//   Compose) until it's gone, however it went. While owned the box has no caret and no focus ring.
// - "wiiuchatpad": the GamePad's compose keys are up. The box reads "Chatting using GamePad" in
//   place of "Start chatting!" from then until they're gone.
// Each script also sets a window global with the state, so a box mounted later starts from it.
// The box keeps DOM focus for the keys' text and loses its caret and ring by CSS alone: a blur
// would read as the field leaving and close the compose keys.
// Only GamePadChat's Chat and Compose modes count: the Wii Remote and the TV pointer drive the
// page's own keyboard, which leaves the chat mode Off, so the box keeps its caret and its typed text.

#pragma once

#include "GamePadChat.h"

#include <string>

namespace TwitchTV {

class ChatPrompt {
public:
    static constexpr const char* kRest = "Start chatting!";
    static constexpr const char* kPad = "Chatting using GamePad";

    // The text the TV's box shows with nothing typed.
    static const char* text(bool padComposing) { return padComposing ? kPad : kRest; }

    static bool padComposing(const GamePadChat& chat) { return chat.mode() == GamePadChat::Mode::Compose; }

    static bool padOwns(const GamePadChat& chat) { return chat.mode() != GamePadChat::Mode::Off; }

    // The owner in the log: a fixed word.
    static const char* owner(bool padOwns) { return padOwns ? "the GamePad" : "the TV"; }

    // Once a loop: true when the page has to hear a new state, which is then padComposing(chat).
    bool changed(const GamePadChat& chat)
    {
        bool now = padComposing(chat);
        if (now == m_sent)
            return false;
        m_sent = now;
        return true;
    }

    // Once a loop: true when the page has to hear a new owner, which is then padOwns(chat). The
    // first loop and the first after resendOwner() always say it.
    bool ownerChanged(const GamePadChat& chat)
    {
        int now = padOwns(chat) ? 1 : 0;
        if (now == m_ownerSent)
            return false;
        m_ownerSent = now;
        return true;
    }

    // A new page has none of the globals: the owner goes again on the next loop.
    void resendOwner() { m_ownerSent = -1; }

    static std::string script(bool on)
    {
        const char* v = on ? "true" : "false";
        return std::string("window.sstChatPad=") + v + ";window.dispatchEvent(new CustomEvent('wiiuchatpad',{detail:" + v + "}))";
    }

    static std::string ownerScript(bool padOwns)
    {
        const char* v = padOwns ? "true" : "false";
        return std::string("window.sstChatOwned=") + v + ";window.dispatchEvent(new CustomEvent('wiiuchatowner',{detail:" + v + "}))";
    }

private:
    bool m_sent { false };
    int m_ownerSent { -1 };
};

}
