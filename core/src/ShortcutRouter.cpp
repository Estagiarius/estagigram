/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/ShortcutRouter.hpp"

#include <cctype>

namespace estagigram {
namespace core {

ShortcutAction::Enum ShortcutRouter::route(const KeyEventInfo& ev) {
    // Enter / Shift+Enter no compositor (Conversation ou HubQuickReplyCard)
    if (ev.key_code == kKeyReturn || ev.key_code == kKeyEnter || ev.key_code == '\r' || ev.key_code == '\n') {
        if (ev.screen == ShortcutScreen::Conversation || ev.screen == ShortcutScreen::QuickReplyCard) {
            if (ev.text_input_focused) {
                if (ev.shift_pressed) return ShortcutAction::InsertNewline;
                return ev.enter_sends ? ShortcutAction::SendMessage : ShortcutAction::InsertNewline;
            }
        }
        if (ev.screen == ShortcutScreen::ChatList && !ev.text_input_focused) {
            return ShortcutAction::OpenSelectedChat;
        }
        return ShortcutAction::None;
    }

    if (ev.key_code == kKeyEscape || ev.key_code == 27) {
        return ShortcutAction::CancelOrBlur;
    }

    // Regra de seguranca RNF-05: nunca interceptar letras/delete enquanto campo de texto tiver foco!
    if (ev.text_input_focused) {
        return ShortcutAction::None;
    }

    if (ev.ctrl_pressed || ev.alt_pressed) {
        return ShortcutAction::None;
    }

    if (ev.key_code == kKeyDelete || ev.key_code == kKeyBackspace) {
        if (ev.screen == ShortcutScreen::Conversation) {
            return ShortcutAction::DeleteSelected;
        }
        return ShortcutAction::None;
    }

    if (ev.key_code >= 0 && ev.key_code <= 127) {
        char ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ev.key_code)));
        switch (ch) {
            case 'T':
                if (ev.screen == ShortcutScreen::ChatList || ev.screen == ShortcutScreen::Conversation)
                    return ShortcutAction::ScrollTop;
                break;
            case 'B':
                if (ev.screen == ShortcutScreen::ChatList || ev.screen == ShortcutScreen::Conversation)
                    return ShortcutAction::ScrollBottom;
                break;
            case 'S':
                if (ev.screen == ShortcutScreen::ChatList || ev.screen == ShortcutScreen::Conversation)
                    return ShortcutAction::OpenSearch;
                break;
            case 'R':
                if (ev.screen == ShortcutScreen::Conversation)
                    return ShortcutAction::ReplySelected;
                break;
            case 'E':
                if (ev.screen == ShortcutScreen::Conversation)
                    return ShortcutAction::EditSelected;
                break;
            case 'F':
                if (ev.screen == ShortcutScreen::Conversation)
                    return ShortcutAction::ForwardSelected;
                break;
            case 'N':
                if (ev.screen == ShortcutScreen::ChatList)
                    return ShortcutAction::NewChat;
                break;
            case 'P':
                if (ev.screen == ShortcutScreen::ChatList)
                    return ShortcutAction::NextFolder;
                break;
            default:
                break;
        }
    }
    return ShortcutAction::None;
}

} // namespace core
} // namespace estagigram
