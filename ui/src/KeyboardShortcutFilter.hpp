/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_UI_KEYBOARD_SHORTCUT_FILTER_HPP
#define ESTAGIGRAM_UI_KEYBOARD_SHORTCUT_FILTER_HPP

#include "estagigram/core/ShortcutRouter.hpp"

#include <QObject>
#include <QString>

class KeyboardShortcutFilter : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString currentScreen READ currentScreen WRITE setCurrentScreen NOTIFY currentScreenChanged)
    Q_PROPERTY(bool textInputFocused READ textInputFocused WRITE setTextInputFocused NOTIFY textInputFocusedChanged)
    Q_PROPERTY(bool enterSends READ enterSends WRITE setEnterSends NOTIFY enterSendsChanged)

public:
    explicit KeyboardShortcutFilter(QObject* parent = NULL);

    QString currentScreen() const { return m_screenName; }
    void setCurrentScreen(const QString& screen);

    bool textInputFocused() const { return m_textInputFocused; }
    void setTextInputFocused(bool focused);

    bool enterSends() const { return m_enterSends; }
    void setEnterSends(bool v);

signals:
    void currentScreenChanged();
    void textInputFocusedChanged();
    void enterSendsChanged();

    void scrollTopRequested();
    void scrollBottomRequested();
    void searchRequested();
    void replyRequested();
    void editRequested();
    void forwardRequested();
    void newChatRequested();
    void nextFolderRequested();
    void deleteRequested();
    void openSelectedChatRequested();
    void sendMessageRequested();
    void insertNewlineRequested();
    void cancelOrBlurRequested();

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event);

private:
    QString m_screenName;
    estagigram::core::ShortcutScreen::Enum m_screen;
    bool m_textInputFocused;
    bool m_enterSends;
};

#endif
