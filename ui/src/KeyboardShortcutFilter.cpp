/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "KeyboardShortcutFilter.hpp"

#include <QEvent>
#include <QKeyEvent>

KeyboardShortcutFilter::KeyboardShortcutFilter(QObject* parent)
    : QObject(parent)
    , m_screenName("chat_list")
    , m_screen(estagigram::core::ShortcutScreen::ChatList)
    , m_textInputFocused(false)
    , m_enterSends(true)
{
}

void KeyboardShortcutFilter::setCurrentScreen(const QString& screen)
{
    if (m_screenName == screen) return;
    m_screenName = screen;
    if (screen == "conversation") {
        m_screen = estagigram::core::ShortcutScreen::Conversation;
    } else if (screen == "quick_reply") {
        m_screen = estagigram::core::ShortcutScreen::QuickReplyCard;
    } else if (screen == "chat_list") {
        m_screen = estagigram::core::ShortcutScreen::ChatList;
    } else {
        m_screen = estagigram::core::ShortcutScreen::Other;
    }
    emit currentScreenChanged();
}

void KeyboardShortcutFilter::setTextInputFocused(bool focused)
{
    if (m_textInputFocused == focused) return;
    m_textInputFocused = focused;
    emit textInputFocusedChanged();
}

void KeyboardShortcutFilter::setEnterSends(bool v)
{
    if (m_enterSends == v) return;
    m_enterSends = v;
    emit enterSendsChanged();
}

bool KeyboardShortcutFilter::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        QKeyEvent* ke = static_cast<QKeyEvent*>(event);
        estagigram::core::KeyEventInfo info;
        info.key_code = ke->key();
        info.shift_pressed = (ke->modifiers() & Qt::ShiftModifier) != 0;
        info.alt_pressed = (ke->modifiers() & Qt::AltModifier) != 0;
        info.ctrl_pressed = (ke->modifiers() & Qt::ControlModifier) != 0;
        info.text_input_focused = m_textInputFocused;
        info.enter_sends = m_enterSends;
        info.screen = m_screen;

        estagigram::core::ShortcutAction::Enum act = estagigram::core::ShortcutRouter::route(info);
        switch (act) {
            case estagigram::core::ShortcutAction::ScrollTop: emit scrollTopRequested(); return true;
            case estagigram::core::ShortcutAction::ScrollBottom: emit scrollBottomRequested(); return true;
            case estagigram::core::ShortcutAction::OpenSearch: emit searchRequested(); return true;
            case estagigram::core::ShortcutAction::ReplySelected: emit replyRequested(); return true;
            case estagigram::core::ShortcutAction::EditSelected: emit editRequested(); return true;
            case estagigram::core::ShortcutAction::ForwardSelected: emit forwardRequested(); return true;
            case estagigram::core::ShortcutAction::NewChat: emit newChatRequested(); return true;
            case estagigram::core::ShortcutAction::NextFolder: emit nextFolderRequested(); return true;
            case estagigram::core::ShortcutAction::DeleteSelected: emit deleteRequested(); return true;
            case estagigram::core::ShortcutAction::OpenSelectedChat: emit openSelectedChatRequested(); return true;
            case estagigram::core::ShortcutAction::SendMessage: emit sendMessageRequested(); return true;
            case estagigram::core::ShortcutAction::InsertNewline: emit insertNewlineRequested(); return false;
            case estagigram::core::ShortcutAction::CancelOrBlur: emit cancelOrBlurRequested(); return true;
            case estagigram::core::ShortcutAction::None:
            default:
                break;
        }
    }
    return QObject::eventFilter(watched, event);
}
