// The page's text field reports and A, the way EngineThread.cpp hands them to the page keyboard
// and the GamePad chat screen. With a GamePad there the TV page's chat box never gets the page's
// keyboard: its focus, a tap on it and A on it bring the chat screen, and only the compose keys
// come up for it. Every other field gets the page's keyboard as always, and so does the chat box
// with no GamePad. Templates over the keyboard (Present::PageKeyboard), the view and the field, so
// the Mac can test them with stand-ins.

#pragma once

#include "GamePadChat.h"

namespace TwitchTV {

// What a tap or A on a field came to.
enum class ChatFieldTap {
    // Nothing for the field: the chat screen is up, or no field has focus.
    Nothing,
    // The chat screen came up for the chat box.
    ChatScreen,
    // The page's keyboard got it.
    Keyboard,
};

// A page field took focus. True when the compose keys are owed for it.
template <class Keyboard, class Field>
bool chatFieldFocused(GamePadChat& chat, Keyboard& keyboard, const Field& field, bool gamePad)
{
    switch (chat.fieldFocused(gamePad)) {
    case GamePadChat::Focus::Page:
        keyboard.focused(field);
        return false;
    case GamePadChat::Focus::Hold:
    case GamePadChat::Focus::Wait:
        keyboard.heldFocus(field);
        return false;
    case GamePadChat::Focus::Compose:
        keyboard.heldFocus(field);
        return true;
    }
    return false;
}

// After input and after the engine's turn: a focus that waited gets the page's keyboard when
// nothing asked for the chat screen in that turn, with what the field holds now. True when it did.
template <class Field, class Keyboard, class View>
bool chatFieldSettle(GamePadChat& chat, Keyboard& keyboard, View& view)
{
    if (chat.settle() != GamePadChat::Focus::Page)
        return false;
    Field field;
    if (!view.focusedTextField(field))
        return false;
    keyboard.focused(field);
    return true;
}

// The engine's tap on the field that kept focus.
template <class Keyboard, class Field>
ChatFieldTap chatFieldTapped(GamePadChat& chat, Keyboard& keyboard, const Field& field, bool gamePad)
{
    if (!chat.mirror())
        return ChatFieldTap::Nothing;
    if (chat.reopen(gamePad))
        return ChatFieldTap::ChatScreen;
    keyboard.tapped(field);
    return ChatFieldTap::Keyboard;
}

// A on the GamePad with the chat screen off. Nothing means A goes on to the page.
template <class Keyboard, class View>
ChatFieldTap chatFieldPressA(GamePadChat& chat, Keyboard& keyboard, View& view, bool gamePad)
{
    if (!chat.mirror())
        return ChatFieldTap::Nothing;
    if (keyboard.fieldFocused() && chat.reopen(gamePad))
        return ChatFieldTap::ChatScreen;
    return keyboard.pressA(view) ? ChatFieldTap::Keyboard : ChatFieldTap::Nothing;
}

} // namespace TwitchTV
