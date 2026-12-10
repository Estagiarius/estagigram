/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "ChatListModel.hpp"
#include "IpcClient.hpp"
#include "LocalDbReader.hpp"

#include <algorithm>

namespace {
bool chatSortLess(const QVariantMap& a, const QVariantMap& b)
{
    bool ap = a.value("is_pinned").toBool();
    bool bp = b.value("is_pinned").toBool();
    if (ap != bp) return ap;
    qint64 ao = a.value("sort_order").toLongLong();
    qint64 bo = b.value("sort_order").toLongLong();
    if (ao != bo) return ao > bo;
    return a.value("last_msg_date").toLongLong() > b.value("last_msg_date").toLongLong();
}
}

ChatListModel::ChatListModel(IpcClient* ipc, LocalDbReader* db, QObject* parent)
    : bb::cascades::DataModel(parent)
    , m_ipc(ipc)
    , m_db(db)
    , m_activeFolderId(0)
{
    connect(m_ipc, SIGNAL(eventReceived(QString, QVariantMap)),
            this, SLOT(onEvent(QString, QVariantMap)));
    connect(m_ipc, SIGNAL(responseReceived(QString, bool, QVariantMap, QVariantMap)),
            this, SLOT(onResponse(QString, bool, QVariantMap, QVariantMap)));
}

int ChatListModel::childCount(const QVariantList& indexPath)
{
    if (indexPath.isEmpty()) return m_items.size();
    return 0;
}

bool ChatListModel::hasChildren(const QVariantList& indexPath)
{
    return indexPath.isEmpty() && !m_items.isEmpty();
}

QString ChatListModel::itemType(const QVariantList&)
{
    return "chat";
}

QVariant ChatListModel::data(const QVariantList& indexPath)
{
    if (indexPath.size() != 1) return QVariant();
    int idx = indexPath.at(0).toInt();
    if (idx < 0 || idx >= m_items.size()) return QVariant();
    return m_items.at(idx);
}

void ChatListModel::setActiveFolderId(qint64 folderId)
{
    if (m_activeFolderId == folderId) return;
    m_activeFolderId = folderId;
    emit activeFolderIdChanged(folderId);
    loadFromCache();
    refreshFromEngine();
}

void ChatListModel::loadFromCache()
{
    if (!m_db) return;
    QVariantList cachedFolders = m_db->loadCachedFolders();
    if (!cachedFolders.isEmpty()) {
        QVariantMap allTab;
        allTab["folder_id"] = static_cast<qint64>(0);
        allTab["title"] = "Todas";
        m_folders.clear();
        m_folders.append(allTab);
        for (int i = 0; i < cachedFolders.size(); ++i) {
            m_folders.append(cachedFolders.at(i));
        }
        emit foldersChanged();
    }

    QVariantList cached = m_db->loadCachedChats(m_activeFolderId, 60);
    m_items.clear();
    for (int i = 0; i < cached.size(); ++i) {
        m_items.append(cached.at(i).toMap());
    }
    sortChats();
    emit itemsChanged(bb::cascades::DataModelChangeType::Init);
    emit countChanged();
}

void ChatListModel::refreshFromEngine()
{
    if (!m_ipc || !m_ipc->isConnected()) return;
    QVariantMap p;
    p["folder_id"] = m_activeFolderId;
    p["limit"] = 60;
    p["offset"] = 0;
    m_chatsReqId = m_ipc->sendCommand("chats.list", p);
    m_foldersReqId = m_ipc->sendCommand("folders.list");
}

void ChatListModel::cycleNextFolder()
{
    if (m_folders.isEmpty()) return;
    int cur = 0;
    for (int i = 0; i < m_folders.size(); ++i) {
        if (m_folders.at(i).toMap().value("folder_id").toLongLong() == m_activeFolderId) {
            cur = i;
            break;
        }
    }
    int next = (cur + 1) % m_folders.size();
    setActiveFolderId(m_folders.at(next).toMap().value("folder_id").toLongLong());
}

void ChatListModel::togglePin(qint64 chatId, bool currentlyPinned)
{
    QVariantMap p;
    p["chat_id"] = chatId;
    p["pinned"] = !currentlyPinned;
    m_ipc->sendCommand("chats.pin", p);
}

void ChatListModel::toggleMute(qint64 chatId, bool currentlyMuted)
{
    QVariantMap p;
    p["chat_id"] = chatId;
    p["muted"] = !currentlyMuted;
    m_ipc->sendCommand("chats.mute", p);
}

void ChatListModel::markRead(qint64 chatId)
{
    QVariantMap p;
    p["chat_id"] = chatId;
    m_ipc->sendCommand("chats.mark_read", p);
}

QVariantMap ChatListModel::chatAt(int index) const
{
    if (index < 0 || index >= m_items.size()) return QVariantMap();
    return m_items.at(index);
}

QVariantMap ChatListModel::findChatById(qint64 chatId) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).value("chat_id").toLongLong() == chatId) {
            return m_items.at(i);
        }
    }
    return QVariantMap();
}

void ChatListModel::sortChats()
{
    std::sort(m_items.begin(), m_items.end(), chatSortLess);
}

void ChatListModel::upsertChatItem(const QVariantMap& chat)
{
    qint64 cid = chat.value("chat_id").toLongLong();
    int oldIdx = -1;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).value("chat_id").toLongLong() == cid) {
            oldIdx = i;
            break;
        }
    }

    if (oldIdx >= 0) {
        m_items[oldIdx] = chat;
        bool leftOk = (oldIdx == 0) || !chatSortLess(chat, m_items.at(oldIdx - 1));
        bool rightOk = (oldIdx + 1 >= m_items.size()) || !chatSortLess(m_items.at(oldIdx + 1), chat);
        if (leftOk && rightOk) {
            QVariantList idx;
            idx.append(oldIdx);
            emit itemUpdated(idx);
            return;
        }

        m_items.removeAt(oldIdx);
        QVariantList remIdx;
        remIdx.append(oldIdx);
        emit itemRemoved(remIdx);

        QList<QVariantMap>::iterator it = std::lower_bound(m_items.begin(), m_items.end(), chat, chatSortLess);
        int newIdx = static_cast<int>(it - m_items.begin());
        m_items.insert(newIdx, chat);
        QVariantList addIdx;
        addIdx.append(newIdx);
        emit itemAdded(addIdx);
        return;
    }

    QList<QVariantMap>::iterator it = std::lower_bound(m_items.begin(), m_items.end(), chat, chatSortLess);
    int insertIdx = static_cast<int>(it - m_items.begin());
    m_items.insert(insertIdx, chat);
    QVariantList addIdx;
    addIdx.append(insertIdx);
    emit itemAdded(addIdx);
    emit countChanged();
}

void ChatListModel::onEvent(const QString& eventName, const QVariantMap& payload)
{
    if (eventName == "chat.updated") {
        upsertChatItem(payload);
    } else if (eventName == "folders.updated") {
        m_foldersReqId = m_ipc->sendCommand("folders.list");
    } else if (eventName == "auth.state_changed" && payload.value("state").toString() == "ready") {
        refreshFromEngine();
    }
}

void ChatListModel::onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap&)
{
    if (!ok) return;
    if (reqId == m_chatsReqId) {
        QVariantList arr = result.value("chats").toList();
        m_items.clear();
        for (int i = 0; i < arr.size(); ++i) {
            m_items.append(arr.at(i).toMap());
        }
        sortChats();
        emit itemsChanged(bb::cascades::DataModelChangeType::Init);
        emit countChanged();
    } else if (reqId == m_foldersReqId) {
        QVariantList arr = result.value("folders").toList();
        QVariantMap allTab;
        allTab["folder_id"] = static_cast<qint64>(0);
        allTab["title"] = "Todas";
        m_folders.clear();
        m_folders.append(allTab);
        for (int i = 0; i < arr.size(); ++i) {
            m_folders.append(arr.at(i));
        }
        emit foldersChanged();
    }
}
