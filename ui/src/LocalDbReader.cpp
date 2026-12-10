/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "LocalDbReader.hpp"

#include <QDir>
#include <QFile>
#include <QSqlQuery>

LocalDbReader::LocalDbReader(QObject* parent)
    : QObject(parent)
    , m_opened(false)
{
}

LocalDbReader::~LocalDbReader()
{
    if (m_opened) {
        m_db.close();
    }
}

bool LocalDbReader::openReadOnly()
{
    if (m_opened) return true;
    QString dbPath = QDir::homePath() + "/estagigram.db";
    if (!QFile::exists(dbPath)) {
        QString alt = QDir::homePath() + "/data/estagigram.db";
        if (QFile::exists(alt)) dbPath = alt;
    }
    if (!QFile::exists(dbPath)) {
        return false;
    }
    m_db = QSqlDatabase::addDatabase("QSQLITE", "estagigram_ui_ro");
    m_db.setDatabaseName(dbPath);
    if (!m_db.open()) {
        return false;
    }
    QSqlQuery q(m_db);
    q.exec("PRAGMA query_only = ON;");
    m_opened = true;
    return true;
}

QVariantList LocalDbReader::loadCachedChats(qint64 folderId, int limit)
{
    QVariantList list;
    if (!openReadOnly()) return list;

    QSqlQuery q(m_db);
    if (folderId > 0) {
        q.prepare(
            "SELECT c.chat_id, c.chat_type, c.title, c.username, c.is_pinned, c.is_muted, c.unread_count, "
            "c.last_msg_id, c.last_msg_preview, c.last_msg_date, c.last_msg_is_out, c.last_msg_send_state, c.sort_order "
            "FROM chats c INNER JOIN chat_folder_items fi ON fi.chat_id = c.chat_id "
            "WHERE fi.folder_id = :fid AND c.is_archived = 0 "
            "ORDER BY c.is_pinned DESC, c.sort_order DESC, c.last_msg_date DESC LIMIT :lim;"
        );
        q.bindValue(":fid", folderId);
    } else {
        q.prepare(
            "SELECT chat_id, chat_type, title, username, is_pinned, is_muted, unread_count, "
            "last_msg_id, last_msg_preview, last_msg_date, last_msg_is_out, last_msg_send_state, sort_order "
            "FROM chats WHERE is_archived = 0 "
            "ORDER BY is_pinned DESC, sort_order DESC, last_msg_date DESC LIMIT :lim;"
        );
    }
    q.bindValue(":lim", limit);
    if (!q.exec()) return list;

    while (q.next()) {
        QVariantMap m;
        m["chat_id"] = q.value(0);
        m["chat_type"] = q.value(1);
        m["title"] = q.value(2);
        m["username"] = q.value(3);
        m["is_pinned"] = (q.value(4).toInt() != 0);
        m["is_muted"] = (q.value(5).toInt() != 0);
        m["unread_count"] = q.value(6);
        m["last_msg_id"] = q.value(7);
        m["last_msg_preview"] = q.value(8);
        m["last_msg_date"] = q.value(9);
        m["last_msg_is_out"] = (q.value(10).toInt() != 0);
        m["last_msg_send_state"] = q.value(11);
        m["sort_order"] = q.value(12);
        list.append(m);
    }
    return list;
}

QVariantList LocalDbReader::loadCachedFolders()
{
    QVariantList list;
    if (!openReadOnly()) return list;
    QSqlQuery q(m_db);
    if (!q.exec("SELECT folder_id, title, sort_index FROM chat_folders ORDER BY sort_index ASC;")) {
        return list;
    }
    while (q.next()) {
        QVariantMap m;
        m["folder_id"] = q.value(0);
        m["title"] = q.value(1);
        m["sort_index"] = q.value(2);
        list.append(m);
    }
    return list;
}

QVariantList LocalDbReader::loadCachedMessages(qint64 chatId, int limit)
{
    QVariantList list;
    if (!openReadOnly()) return list;
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT chat_id, msg_id, sender_name, is_outgoing, content_type, text_plain, reply_to_msg_id, "
        "reply_preview_text, forward_from_name, is_edited, send_state, media_file_id, media_local_path, "
        "media_thumb_path, media_mime, media_file_name, media_size_bytes, media_duration_sec, "
        "web_preview_url, web_preview_title, web_preview_desc, created_at "
        "FROM messages WHERE chat_id = :cid "
        "ORDER BY (CASE WHEN msg_id <= 0 THEN 1 ELSE 0 END) DESC, "
        "(CASE WHEN msg_id > 0 THEN msg_id ELSE created_at END) DESC, msg_id ASC LIMIT :lim;"
    );
    q.bindValue(":cid", chatId);
    q.bindValue(":lim", limit);
    if (!q.exec()) return list;

    QVariantList rev;
    while (q.next()) {
        QVariantMap m;
        m["chat_id"] = q.value(0);
        m["msg_id"] = q.value(1);
        m["sender_name"] = q.value(2);
        m["is_outgoing"] = (q.value(3).toInt() != 0);
        m["content_type"] = q.value(4);
        m["text_plain"] = q.value(5);
        m["html"] = q.value(5);
        m["reply_to_msg_id"] = q.value(6);
        m["reply_preview_text"] = q.value(7);
        m["forward_from_name"] = q.value(8);
        m["is_edited"] = (q.value(9).toInt() != 0);
        m["send_state"] = q.value(10);
        m["media_file_id"] = q.value(11);
        m["media_local_path"] = q.value(12);
        m["media_thumb_path"] = q.value(13);
        m["media_mime"] = q.value(14);
        m["media_file_name"] = q.value(15);
        m["media_size_bytes"] = q.value(16);
        m["media_duration_sec"] = q.value(17);
        m["web_preview_url"] = q.value(18);
        m["web_preview_title"] = q.value(19);
        m["web_preview_desc"] = q.value(20);
        m["created_at"] = q.value(21);
        rev.append(m);
    }
    for (int i = rev.size() - 1; i >= 0; --i) {
        list.append(rev.at(i));
    }
    return list;
}

QVariantMap LocalDbReader::computeActiveFrameSummary()
{
    QVariantMap out;
    out["total_unread"] = 0;
    out["private_unread"] = 0;
    out["group_unread"] = 0;
    out["channel_unread"] = 0;
    out["last_chat_title"] = "Estagigram";
    out["last_preview"] = "Nenhuma mensagem nova";

    if (!openReadOnly()) return out;

    int total = 0, priv = 0, grp = 0, chan = 0;
    QSqlQuery q(m_db);
    if (q.exec("SELECT chat_type, SUM(unread_count) FROM chats WHERE unread_count > 0 GROUP BY chat_type;")) {
        while (q.next()) {
            QString t = q.value(0).toString();
            int cnt = q.value(1).toInt();
            total += cnt;
            if (t == "private" || t == "secret") priv += cnt;
            else if (t == "channel") chan += cnt;
            else grp += cnt;
        }
    }
    out["total_unread"] = total;
    out["private_unread"] = priv;
    out["group_unread"] = grp;
    out["channel_unread"] = chan;

    QSqlQuery q2(m_db);
    if (q2.exec("SELECT title, last_msg_preview FROM chats ORDER BY last_msg_date DESC LIMIT 1;") && q2.next()) {
        out["last_chat_title"] = q2.value(0);
        out["last_preview"] = q2.value(1);
    }
    return out;
}

QString LocalDbReader::getSetting(const QString& key, const QString& defVal)
{
    if (!openReadOnly()) return defVal;
    QSqlQuery q(m_db);
    q.prepare("SELECT value FROM app_settings WHERE key = :k;");
    q.bindValue(":k", key);
    if (q.exec() && q.next()) {
        return q.value(0).toString();
    }
    return defVal;
}
