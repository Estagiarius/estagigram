/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "MessageListModel.hpp"
#include "IpcClient.hpp"
#include "LocalDbReader.hpp"

#include <algorithm>

namespace {
bool messageChronoLess(const QVariantMap& a, const QVariantMap& b)
{
    qint64 aid = a.value("msg_id").toLongLong();
    qint64 bid = b.value("msg_id").toLongLong();
    bool aLocal = (aid <= 0);
    bool bLocal = (bid <= 0);
    if (aLocal != bLocal) return !aLocal; // servidor (msg_id > 0) sempre antes de pendentes locais
    if (!aLocal) return aid < bid;        // ordem estrita do servidor Telegram
    qint64 at = a.value("created_at").toLongLong();
    qint64 bt = b.value("created_at").toLongLong();
    if (at != bt) return at < bt;
    return aid > bid; // -1 foi enviado antes de -2
}
}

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
            bool leftOk = (existingPos == 0) || !messageChronoLess(payload, m_messages.at(existingPos - 1));
            bool rightOk = (existingPos + 1 >= m_messages.size()) || !messageChronoLess(m_messages.at(existingPos + 1), payload);
            if (leftOk && rightOk) {
                QVariantList idx;
                idx.append(existingPos);
                emit itemUpdated(idx);
                return;
            }
            m_messages.removeAt(existingPos);
            QVariantList remIdx;
            remIdx.append(existingPos);
            emit itemRemoved(remIdx);

            QList<QVariantMap>::iterator it = std::lower_bound(m_messages.begin(), m_messages.end(), payload, messageChronoLess);
            int newPos = static_cast<int>(it - m_messages.begin());
            m_messages.insert(newPos, payload);
            QVariantList addIdx;
            addIdx.append(newPos);
            emit itemAdded(addIdx);
            return;
        }
        QList<QVariantMap>::iterator it = std::lower_bound(m_messages.begin(), m_messages.end(), payload, messageChronoLess);
        int insertPos = static_cast<int>(it - m_messages.begin());
        bool appendedAtEnd = (insertPos == m_messages.size());
        m_messages.insert(insertPos, payload);
        QVariantList idx;
        idx.append(insertPos);
        emit itemAdded(idx);
        emit countChanged();
        if (appendedAtEnd) {
            emit messageAppended();
        }
    } else if (eventName == "messages.history_updated") {
        m_loadingOlder = false;
        emit loadingOlderChanged(false);
        QVariantList incoming = payload.value("messages").toList();
        if (incoming.isEmpty()) return;

        for (int k = 0; k < incoming.size(); ++k) {
            QVariantMap item = incoming.at(k).toMap();
            qint64 mid = item.value("msg_id").toLongLong();
            QString uuid = item.value("client_uuid").toString();
            int existing = (mid != 0) ? indexOfMessageId(mid) : -1;
            if (existing < 0 && !uuid.isEmpty()) {
                for (int i = 0; i < m_messages.size(); ++i) {
                    if (m_messages.at(i).value("client_uuid").toString() == uuid) {
                        existing = i;
                        break;
                    }
                }
            }
            if (existing >= 0) {
                m_messages[existing] = item;
            } else {
                m_messages.append(item);
            }
        }
        std::sort(m_messages.begin(), m_messages.end(), messageChronoLess);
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
                bool leftOk = (i == 0) || !messageChronoLess(payload, m_messages.at(i - 1));
                bool rightOk = (i + 1 >= m_messages.size()) || !messageChronoLess(m_messages.at(i + 1), payload);
                if (leftOk && rightOk) {
                    QVariantList idx;
                    idx.append(i);
                    emit itemUpdated(idx);
                    return;
                }
                m_messages.removeAt(i);
                QVariantList remIdx;
                remIdx.append(i);
                emit itemRemoved(remIdx);

                QList<QVariantMap>::iterator it = std::lower_bound(m_messages.begin(), m_messages.end(), payload, messageChronoLess);
                int newPos = static_cast<int>(it - m_messages.begin());
                m_messages.insert(newPos, payload);
                QVariantList addIdx;
                addIdx.append(newPos);
                emit itemAdded(addIdx);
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
        std::sort(m_messages.begin(), m_messages.end(), messageChronoLess);
        emit itemsChanged(bb::cascades::DataModelChangeType::Init);
        emit countChanged();
    } else if (reqId == m_olderReqId) {
        QVariantList arr = result.value("messages").toList();
        if (!arr.isEmpty()) {
            for (int i = 0; i < arr.size(); ++i) {
                QVariantMap item = arr.at(i).toMap();
                qint64 mid = item.value("msg_id").toLongLong();
                int existing = (mid != 0) ? indexOfMessageId(mid) : -1;
                if (existing >= 0) {
                    m_messages[existing] = item;
                } else {
                    m_messages.append(item);
                }
            }
            std::sort(m_messages.begin(), m_messages.end(), messageChronoLess);
            emit itemsChanged(bb::cascades::DataModelChangeType::Init);
            emit countChanged();
        }
    }
}
