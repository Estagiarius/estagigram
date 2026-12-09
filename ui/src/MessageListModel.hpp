/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_UI_MESSAGE_LIST_MODEL_HPP
#define ESTAGIGRAM_UI_MESSAGE_LIST_MODEL_HPP

#include <bb/cascades/DataModel>
#include <QList>
#include <QVariantList>
#include <QVariantMap>

class IpcClient;
class LocalDbReader;

class MessageListModel : public bb::cascades::DataModel {
    Q_OBJECT
    Q_PROPERTY(qint64 chatId READ chatId NOTIFY chatIdChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool loadingOlder READ isLoadingOlder NOTIFY loadingOlderChanged)

public:
    explicit MessageListModel(IpcClient* ipc, LocalDbReader* db, QObject* parent = NULL);

    virtual int childCount(const QVariantList& indexPath);
    virtual bool hasChildren(const QVariantList& indexPath);
    virtual QString itemType(const QVariantList& indexPath);
    virtual QVariant data(const QVariantList& indexPath);

    qint64 chatId() const { return m_chatId; }
    int count() const { return m_messages.size(); }
    bool isLoadingOlder() const { return m_loadingOlder; }

    Q_INVOKABLE void openChat(qint64 chatId);
    Q_INVOKABLE void loadOlder();
    Q_INVOKABLE void sendText(const QString& text, qint64 replyToMsgId = 0);
    Q_INVOKABLE void editMessage(qint64 msgId, const QString& newText);
    Q_INVOKABLE void deleteMessage(qint64 msgId, bool forEveryone);
    Q_INVOKABLE void forwardMessage(qint64 fromChatId, qint64 toChatId, qint64 msgId);
    Q_INVOKABLE QVariantMap messageAt(int index) const;
    Q_INVOKABLE int indexOfMessageId(qint64 msgId) const;

signals:
    void chatIdChanged(qint64 chatId);
    void countChanged();
    void loadingOlderChanged(bool loading);
    void messageAppended();

public slots:
    void onEvent(const QString& eventName, const QVariantMap& payload);
    void onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap& error);

private:
    IpcClient* m_ipc;
    LocalDbReader* m_db;
    qint64 m_chatId;
    QList<QVariantMap > m_messages;
    QString m_histReqId;
    QString m_olderReqId;
    bool m_loadingOlder;
};

#endif
