/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef ESTAGIGRAM_UI_CHAT_LIST_MODEL_HPP
#define ESTAGIGRAM_UI_CHAT_LIST_MODEL_HPP

#include <bb/cascades/DataModel>
#include <QList>
#include <QVariantList>
#include <QVariantMap>

class IpcClient;
class LocalDbReader;

class ChatListModel : public bb::cascades::DataModel {
    Q_OBJECT
    Q_PROPERTY(qint64 activeFolderId READ activeFolderId WRITE setActiveFolderId NOTIFY activeFolderIdChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    explicit ChatListModel(IpcClient* ipc, LocalDbReader* db, QObject* parent = NULL);

    virtual int childCount(const QVariantList& indexPath);
    virtual bool hasChildren(const QVariantList& indexPath);
    virtual QString itemType(const QVariantList& indexPath);
    virtual QVariant data(const QVariantList& indexPath);

    qint64 activeFolderId() const { return m_activeFolderId; }
    void setActiveFolderId(qint64 folderId);
    QVariantList folders() const { return m_folders; }
    int count() const { return m_items.size(); }

    Q_INVOKABLE void loadFromCache();
    Q_INVOKABLE void refreshFromEngine();
    Q_INVOKABLE void cycleNextFolder();
    Q_INVOKABLE void togglePin(qint64 chatId, bool currentlyPinned);
    Q_INVOKABLE void toggleMute(qint64 chatId, bool currentlyMuted);
    Q_INVOKABLE void markRead(qint64 chatId);
    Q_INVOKABLE QVariantMap chatAt(int index) const;
    Q_INVOKABLE QVariantMap findChatById(qint64 chatId) const;

signals:
    void activeFolderIdChanged(qint64 folderId);
    void foldersChanged();
    void countChanged();

public slots:
    void onEvent(const QString& eventName, const QVariantMap& payload);
    void onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap& error);

private:
    IpcClient* m_ipc;
    LocalDbReader* m_db;
    qint64 m_activeFolderId;
    QList<QVariantMap > m_items;
    QVariantList m_folders;
    QString m_chatsReqId;
    QString m_foldersReqId;

    void sortChats();
    void upsertChatItem(const QVariantMap& chat);
};

#endif
