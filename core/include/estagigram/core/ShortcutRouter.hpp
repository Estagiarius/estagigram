/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_CORE_SHORTCUT_ROUTER_HPP
#define ESTAGIGRAM_CORE_SHORTCUT_ROUTER_HPP

namespace estagigram {
namespace core {

// Header estritamente C++98-compativel para compartilhamento entre core (C++20) e ui (C++98)
struct ShortcutScreen {
    enum Enum {
        ChatList = 0,
        Conversation = 1,
        QuickReplyCard = 2,
        Other = 3
    };
};

struct ShortcutAction {
    enum Enum {
        None = 0,
        ScrollTop,
        ScrollBottom,
        OpenSearch,
        ReplySelected,
        EditSelected,
        ForwardSelected,
        NewChat,
        NextFolder,
        DeleteSelected,
        OpenSelectedChat,
        SendMessage,
        InsertNewline,
        CancelOrBlur
    };
};

struct KeyEventInfo {
    int key_code;              // Valores ASCII 'T'/'t' ou Qt::Key_*
    bool shift_pressed;
    bool alt_pressed;
    bool ctrl_pressed;
    bool text_input_focused;
    bool enter_sends;
    ShortcutScreen::Enum screen;

    KeyEventInfo()
        : key_code(0)
        , shift_pressed(false)
        , alt_pressed(false)
        , ctrl_pressed(false)
        , text_input_focused(false)
        , enter_sends(true)
        , screen(ShortcutScreen::ChatList) {}
};

class ShortcutRouter {
public:
    // Codigos compativeis com Qt::Key (Qt 4.8) sem incluir headers do Qt em core/
    static const int kKeyEscape = 0x01000000;
    static const int kKeyReturn = 0x01000004;
    static const int kKeyEnter = 0x01000005;
    static const int kKeyBackspace = 0x01000003;
    static const int kKeyDelete = 0x01000007;

    static ShortcutAction::Enum route(const KeyEventInfo& ev);
};

} // namespace core
} // namespace estagigram

#endif
