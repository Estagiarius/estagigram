/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "MessageListModel.hpp"
#include "IpcClient.hpp"
#include "LocalDbReader.hpp"

MessageListModel::MessageListModel(IpcClient* ipc, LocalDbReader* db, QObject* parent)
    : bb::cascades::DataModel(parent)
    , m_ipc(ipc)
    , m_db(db)
    , m_chatId(0)
    , m_loadingOlder(false)
{
    connect(m_ipc, SIGNAL(eventReceived(QString, QVariantMap)),
            this, SLOT(onEvent(QString, QVariantMap)));
    connect(m_ipc, SIGNAL(responseReceived(QString, bool, QVariantMap, QVariantMap)),
            this, SLOT(onResponse(QString, bool, QVariantMap, QVariantMap)));
}

int MessageListModel::childCount(const QVariantList& indexPath)
{
    if (indexPath.isEmpty()) return m_messages.size();
    return 0;
}

bool MessageListModel::hasChildren(const QVariantList& indexPath)
{
    return indexPath.isEmpty() && !m_messages.isEmpty();
}

QString MessageListModel::itemType(const QVariantList&)
{
    return "message";
}

QVariant MessageListModel::data(const QVariantList& indexPath)
{
    if (indexPath.size() != 1) return QVariant();
    int idx = indexPath.at(0).toInt();
    if (idx < 0 || idx >= m_messages.size()) return QVariant();
    return m_messages.at(idx);
}

void MessageListModel::openChat(qint64 chatId)
{
    m_chatId = chatId;
    emit chatIdChanged(chatId);

    m_messages.clear();
    if (m_db) {
        QVariantList cached = m_db->loadCachedMessages(chatId, 40);
        for (int i = 0; i < cached.size(); ++i) {
            m_messages.append(cached.at(i).toMap());
        }
    }
    emit itemsChanged(bb::cascades::DataModelChangeType::Init);
    emit countChanged();

    if (m_ipc && m_ipc->isConnected()) {
        QVariantMap p;
        p["chat_id"] = chatId;
        p["before_msg_id"] = static_cast<qint64>(0);
        p["limit"] = 50;
        m_histReqId = m_ipc->sendCommand("messages.history", p);

        QVariantMap mr;
        mr["chat_id"] = chatId;
        m_ipc->sendCommand("chats.mark_read", mr);
    }
}

void MessageListModel::loadOlder()
{
    if (m_loadingOlder || m_chatId == 0 || m_messages.isEmpty()) return;
    qint64 oldestId = 0;
    for (int i = 0; i < m_messages.size(); ++i) {
        qint64 mid = m_messages.at(i).value("msg_id").toLongLong();
        if (mid > 0) {
            oldestId = mid;
            break;
        }
    }
    if (oldestId <= 0 || !m_ipc || !m_ipc->isConnected()) return;

    m_loadingOlder = true;
    emit loadingOlderChanged(true);
    QVariantMap p;
    p["chat_id"] = m_chatId;
    p["before_msg_id"] = oldestId;
    p["limit"] = 40;
    m_olderReqId = m_ipc->sendCommand("messages.history", p);
}

void MessageListModel::sendText(const QString& text, qint64 replyToMsgId)
{
    if (m_chatId == 0 || text.trimmed().isEmpty()) return;
    QVariantMap p;
    p["chat_id"] = m_chatId;
    p["text"] = text;
    if (replyToMsgId != 0) p["reply_to_msg_id"] = replyToMsgId;
    m_ipc->sendCommand("messages.send", p);
}

void MessageListModel::editMessage(qint64 msgId, const QString& newText)
{
    if (m_chatId == 0 || msgId <= 0 || newText.trimmed().isEmpty()) return;
    QVariantMap p;
    p["chat_id"] = m_chatId;
    p["msg_id"] = msgId;
    p["text"] = newText;
    m_ipc->sendCommand("messages.edit", p);
}

void MessageListModel::deleteMessage(qint64 msgId, bool forEveryone)
{
    if (m_chatId == 0) return;
    QVariantList ids;
    ids.append(msgId);
    QVariantMap p;
    p["chat_id"] = m_chatId;
    p["msg_ids"] = ids;
    p["for_everyone"] = forEveryone;
    m_ipc->sendCommand("messages.delete", p);
}

void MessageListModel::forwardMessage(qint64 fromChatId, qint64 toChatId, qint64 msgId)
{
    QVariantMap p;
    p["from_chat_id"] = fromChatId;
    p["to_chat_id"] = toChatId;
    p["msg_id"] = msgId;
    m_ipc->sendCommand("messages.forward", p);
}

QVariantMap MessageListModel::messageAt(int index) const
{
    if (index < 0 || index >= m_messages.size()) return QVariantMap();
    return m_messages.at(index);
}

int MessageListModel::indexOfMessageId(qint64 msgId) const
{
    for (int i = 0; i < m_messages.size(); ++i) {
        if (m_messages.at(i).value("msg_id").toLongLong() == msgId) return i;
    }
    return -1;
}

void MessageListModel::onEvent(const QString& eventName, const QVariantMap& payload)
{
    if (payload.value("chat_id").toLongLong() != m_chatId) return;

    if (eventName == "message.added") {
        qint64 mid = payload.value("msg_id").toLongLong();
        QString uuid = payload.value("client_uuid").toString();
        int existingPos = -1;
        if (mid != 0) {
            existingPos = indexOfMessageId(mid);
        }
        if (existingPos < 0 && !uuid.isEmpty()) {
            for (int i = 0; i < m_messages.size(); ++i) {
                if (m_messages.at(i).value("client_uuid").toString() == uuid) {
                    existingPos = i;
                    break;
                }
            }
        }
        if (existingPos >= 0) {
            m_messages[existingPos] = payload;
            QVariantList idx;
            idx.append(existingPos);
            emit itemUpdated(idx);
            return;
        }
        m_messages.append(payload);
        QVariantList idx;
        idx.append(m_messages.size() - 1);
        emit itemAdded(idx);
        emit countChanged();
        emit messageAppended();
    } else if (eventName == "messages.history_updated") {
        m_loadingOlder = false;
        emit loadingOlderChanged(false);
        QVariantList incoming = payload.value("messages").toList();
        if (incoming.isEmpty()) return;

        bool prepended = false;
        for (int k = 0; k < incoming.size(); ++k) {
            QVariantMap item = incoming.at(k).toMap();
            qint64 mid = item.value("msg_id").toLongLong();
            int existing = indexOfMessageId(mid);
            if (existing >= 0) {
                m_messages[existing] = item;
            } else if (!m_messages.isEmpty() && mid > 0 && m_messages.first().value("msg_id").toLongLong() > mid) {
                // Inserido ordenadamente por msg_id
                int insertPos = 0;
                while (insertPos < m_messages.size()) {
                    qint64 curId = m_messages.at(insertPos).value("msg_id").toLongLong();
                    if (curId <= 0 || curId > mid) break;
                    ++insertPos;
                }
                m_messages.insert(insertPos, item);
                prepended = true;
            } else {
                m_messages.append(item);
            }
        }
        Q_UNUSED(prepended);
        emit itemsChanged(bb::cascades::DataModelChangeType::Init);
        emit countChanged();
    } else if (eventName == "message.updated") {
        qint64 mid = payload.value("msg_id").toLongLong();
        QString uuid = payload.value("client_uuid").toString();
        for (int i = 0; i < m_messages.size(); ++i) {
            QString curUuid = m_messages.at(i).value("client_uuid").toString();
            qint64 curMid = m_messages.at(i).value("msg_id").toLongLong();
            if ((!uuid.isEmpty() && curUuid == uuid) || (mid > 0 && curMid == mid)) {
                m_messages[i] = payload;
                QVariantList idx;
                idx.append(i);
                emit itemUpdated(idx);
                return;
            }
        }
    } else if (eventName == "message.deleted") {
        QVariantList ids = payload.value("msg_ids").toList();
        for (int k = 0; k < ids.size(); ++k) {
            qint64 targetId = ids.at(k).toLongLong();
            for (int i = m_messages.size() - 1; i >= 0; --i) {
                if (m_messages.at(i).value("msg_id").toLongLong() == targetId) {
                    m_messages.removeAt(i);
                    QVariantList idx;
                    idx.append(i);
                    emit itemRemoved(idx);
                }
            }
        }
        emit countChanged();
    }
}

void MessageListModel::onResponse(const QString& reqId, bool ok, const QVariantMap& result, const QVariantMap&)
{
    if (reqId == m_olderReqId) {
        m_loadingOlder = false;
        emit loadingOlderChanged(false);
    }
    if (!ok) return;

    if (reqId == m_histReqId) {
        QVariantList arr = result.value("messages").toList();
        m_messages.clear();
        for (int i = 0; i < arr.size(); ++i) {
            m_messages.append(arr.at(i).toMap());
        }
        emit itemsChanged(bb::cascades::DataModelChangeType::Init);
        emit countChanged();
    } else if (reqId == m_olderReqId) {
        QVariantList arr = result.value("messages").toList();
        if (!arr.isEmpty()) {
            for (int i = arr.size() - 1; i >= 0; --i) {
                m_messages.prepend(arr.at(i).toMap());
            }
            emit itemsChanged(bb::cascades::DataModelChangeType::Init);
            emit countChanged();
        }
    }
}
