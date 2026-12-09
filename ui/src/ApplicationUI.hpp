/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_UI_APPLICATION_UI_HPP
#define ESTAGIGRAM_UI_APPLICATION_UI_HPP

#include <bb/system/InvokeRequest>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace bb { namespace cascades { class Application; } }
namespace bb { namespace system { class InvokeManager; } }

class IpcClient;
class LocalDbReader;
class ChatListModel;
class MessageListModel;
class AuthController;
class SearchController;
class SettingsController;
class MediaController;
class ActiveFrameController;
class KeyboardShortcutFilter;

class ApplicationUI : public QObject {
    Q_OBJECT
    Q_PROPERTY(qint64 cardChatId READ cardChatId NOTIFY cardContextChanged)
    Q_PROPERTY(QString cardChatTitle READ cardChatTitle NOTIFY cardContextChanged)
    Q_PROPERTY(QVariantList cardMessages READ cardMessages NOTIFY cardMessagesChanged)
    Q_PROPERTY(QString sharedText READ sharedText NOTIFY shareContextChanged)
    Q_PROPERTY(QString sharedFilePath READ sharedFilePath NOTIFY shareContextChanged)

public:
    explicit ApplicationUI(bb::cascades::Application* app);
    virtual ~ApplicationUI();

    qint64 cardChatId() const { return m_cardChatId; }
    QString cardChatTitle() const { return m_cardChatTitle; }
    QVariantList cardMessages() const { return m_cardMessages; }
    QString sharedText() const { return m_sharedText; }
    QString sharedFilePath() const { return m_sharedFilePath; }

    Q_INVOKABLE void sendQuickReply(qint64 chatId, const QString& text);
    Q_INVOKABLE void closeCardSuccess(const QString& reason = "Sent");
    Q_INVOKABLE void closeCardCancelled();
    Q_INVOKABLE void promoteCardToFullApp(qint64 chatId);

signals:
    void cardContextChanged();
    void cardMessagesChanged();
    void shareContextChanged();
    void openChatRequested(qint64 chatId);
    void shareSheetRequested();

private slots:
    void onInvoked(const bb::system::InvokeRequest& request);
    void onIpcConnected(bool connected);
    void onIpcResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap& error);
    void onThumbnail();

private:
    bb::cascades::Application* m_app;
    bb::system::InvokeManager* m_invoke;
    IpcClient* m_ipc;
    LocalDbReader* m_db;
    ChatListModel* m_chatModel;
    MessageListModel* m_msgModel;
    AuthController* m_auth;
    SearchController* m_search;
    SettingsController* m_settings;
    MediaController* m_media;
    ActiveFrameController* m_activeFrame;
    KeyboardShortcutFilter* m_keys;

    bool m_isCard;
    qint64 m_cardChatId;
    QString m_cardChatTitle;
    QVariantList m_cardMessages;
    QString m_peekReqId;
    QString m_quickReplyReqId;
    QString m_sharedText;
    QString m_sharedFilePath;

    void loadScene(const QString& qmlAsset, bool installCover);
    qint64 extractChatIdFromRequest(const bb::system::InvokeRequest& request);
    void requestCardPeek(qint64 chatId);
};

#endif
