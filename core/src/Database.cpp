/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/Database.hpp"
#include "estagigram/core/SchemaSql.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <ctime>

namespace estagigram::core {
namespace {

class StmtGuard {
public:
    explicit StmtGuard(sqlite3_stmt* s = nullptr) : stmt_(s) {}
    ~StmtGuard() {
        if (stmt_) sqlite3_finalize(stmt_);
    }
    sqlite3_stmt* get() const { return stmt_; }
    sqlite3_stmt** addr() { return &stmt_; }

private:
    sqlite3_stmt* stmt_{nullptr};
};

std::string colText(sqlite3_stmt* s, int idx) {
    const unsigned char* p = sqlite3_column_text(s, idx);
    int n = sqlite3_column_bytes(s, idx);
    if (!p || n <= 0) return {};
    return std::string(reinterpret_cast<const char*>(p), static_cast<std::size_t>(n));
}

void bindText(sqlite3_stmt* s, int idx, const std::string& val) {
    sqlite3_bind_text(s, idx, val.data(), static_cast<int>(val.size()), SQLITE_TRANSIENT);
}

std::string escapeFtsToken(const std::string& q) {
    // Escapa aspas para consultas FTS4 seguras mesmo com entrada arbitraria do usuario
    std::string cleaned;
    cleaned.reserve(q.size() + 2);
    cleaned.push_back('"');
    for (char c : q) {
        if (c == '"') cleaned += "\"\"";
        else cleaned.push_back(c);
    }
    cleaned.push_back('"');
    return cleaned;
}

Chat readChatRow(sqlite3_stmt* s) {
    Chat c;
    c.chat_id = sqlite3_column_int64(s, 0);
    c.chat_type = colText(s, 1);
    c.title = colText(s, 2);
    c.username = colText(s, 3);
    c.avatar_local_path = colText(s, 4);
    c.is_pinned = sqlite3_column_int(s, 5) != 0;
    c.is_archived = sqlite3_column_int(s, 6) != 0;
    c.is_muted = sqlite3_column_int(s, 7) != 0;
    c.unread_count = sqlite3_column_int(s, 8);
    c.last_msg_id = sqlite3_column_int64(s, 9);
    c.last_msg_preview = colText(s, 10);
    c.last_msg_sender = colText(s, 11);
    c.last_msg_date = sqlite3_column_int64(s, 12);
    c.last_msg_is_out = sqlite3_column_int(s, 13) != 0;
    c.last_msg_send_state = sendStateFromString(colText(s, 14));
    c.read_inbox_max_id = sqlite3_column_int64(s, 15);
    c.read_outbox_max_id = sqlite3_column_int64(s, 16);
    c.sort_order = sqlite3_column_int64(s, 17);
    c.draft_text = colText(s, 18);
    return c;
}

Message readMessageRow(sqlite3_stmt* s) {
    Message m;
    m.id = sqlite3_column_int64(s, 0);
    m.chat_id = sqlite3_column_int64(s, 1);
    m.msg_id = sqlite3_column_int64(s, 2);
    m.client_uuid = colText(s, 3);
    m.sender_id = sqlite3_column_int64(s, 4);
    m.sender_name = colText(s, 5);
    m.is_outgoing = sqlite3_column_int(s, 6) != 0;
    m.content_type = contentTypeFromString(colText(s, 7));
    m.text_plain = colText(s, 8);
    m.entities_json = colText(s, 9);
    m.reply_to_msg_id = sqlite3_column_int64(s, 10);
    m.reply_preview_text = colText(s, 11);
    m.forward_from_name = colText(s, 12);
    m.is_edited = sqlite3_column_int(s, 13) != 0;
    m.send_state = sendStateFromString(colText(s, 14));
    m.media_file_id = sqlite3_column_int64(s, 15);
    m.media_local_path = colText(s, 16);
    m.media_thumb_path = colText(s, 17);
    m.media_mime = colText(s, 18);
    m.media_file_name = colText(s, 19);
    m.media_size_bytes = sqlite3_column_int64(s, 20);
    m.media_duration_sec = sqlite3_column_int(s, 21);
    m.media_width = sqlite3_column_int(s, 22);
    m.media_height = sqlite3_column_int(s, 23);
    m.voice_waveform_json = colText(s, 24);
    m.web_preview_url = colText(s, 25);
    m.web_preview_title = colText(s, 26);
    m.web_preview_desc = colText(s, 27);
    m.web_preview_thumb = colText(s, 28);
    m.created_at = sqlite3_column_int64(s, 29);
    m.edited_at = sqlite3_column_int64(s, 30);
    return m;
}

} // namespace

Database::~Database() {
    close();
}

bool Database::open(const std::string& path, std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
    int rc = sqlite3_open_v2(path.c_str(), &db_,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                             nullptr);
    if (rc != SQLITE_OK) {
        if (error) *error = db_ ? sqlite3_errmsg(db_) : "sqlite3_open_v2 failed";
        if (db_) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        return false;
    }
    sqlite3_busy_timeout(db_, 5000);
    return execSqlLocked(kSchemaSql, error);
}

void Database::close() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_) {
#ifdef SQLITE_CHECKPOINT_TRUNCATE
        sqlite3_wal_checkpoint_v2(db_, nullptr, SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr);
#else
        sqlite3_wal_checkpoint_v2(db_, nullptr, SQLITE_CHECKPOINT_RESTART, nullptr, nullptr);
#endif
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool Database::execSqlLocked(const std::string& sql, std::string* error) {
    char* errmsg = nullptr;
    int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
        if (error) *error = errmsg ? errmsg : sqlite3_errmsg(db_);
        if (errmsg) sqlite3_free(errmsg);
        return false;
    }
    return true;
}

std::optional<std::string> Database::getSetting(const std::string& key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT value FROM app_settings WHERE key = ?1;", -1, st.addr(), nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    bindText(st.get(), 1, key);
    if (sqlite3_step(st.get()) == SQLITE_ROW) {
        return colText(st.get(), 0);
    }
    return std::nullopt;
}

std::string Database::getSettingOr(const std::string& key, const std::string& def) const {
    auto v = getSetting(key);
    return v ? *v : def;
}

bool Database::setSetting(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "INSERT OR REPLACE INTO app_settings(key, value, updated_at) VALUES(?1, ?2, strftime('%s','now'));",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st.get(), 1, key);
    bindText(st.get(), 2, value);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::upsertProxy(const ProxyConfig& p) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    const char* sql =
        "INSERT OR REPLACE INTO proxies(proxy_id, server, port, proxy_type, username, secret_or_password, is_enabled, last_ping_ms, updated_at) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, strftime('%s','now'));";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return false;
    if (p.proxy_id > 0) sqlite3_bind_int64(st.get(), 1, p.proxy_id);
    else sqlite3_bind_null(st.get(), 1);
    bindText(st.get(), 2, p.server);
    sqlite3_bind_int(st.get(), 3, p.port);
    bindText(st.get(), 4, p.proxy_type);
    bindText(st.get(), 5, p.username);
    bindText(st.get(), 6, p.secret_or_password);
    sqlite3_bind_int(st.get(), 7, p.is_enabled ? 1 : 0);
    if (p.last_ping_ms >= 0) sqlite3_bind_int(st.get(), 8, p.last_ping_ms);
    else sqlite3_bind_null(st.get(), 8);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

std::vector<ProxyConfig> Database::listProxies() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ProxyConfig> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT proxy_id, server, port, proxy_type, username, secret_or_password, is_enabled, COALESCE(last_ping_ms, -1) "
            "FROM proxies ORDER BY proxy_id ASC;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        ProxyConfig p;
        p.proxy_id = sqlite3_column_int64(st.get(), 0);
        p.server = colText(st.get(), 1);
        p.port = sqlite3_column_int(st.get(), 2);
        p.proxy_type = colText(st.get(), 3);
        p.username = colText(st.get(), 4);
        p.secret_or_password = colText(st.get(), 5);
        p.is_enabled = sqlite3_column_int(st.get(), 6) != 0;
        p.last_ping_ms = sqlite3_column_int(st.get(), 7);
        out.push_back(std::move(p));
    }
    return out;
}

bool Database::enableProxy(std::int64_t proxy_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    if (!execSqlLocked("UPDATE proxies SET is_enabled = 0;")) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE proxies SET is_enabled = 1 WHERE proxy_id = ?1;", -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.get(), 1, proxy_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::disableAllProxies() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    return execSqlLocked("UPDATE proxies SET is_enabled = 0;");
}

bool Database::upsertFolder(const ChatFolder& f) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    {
        StmtGuard upd;
        const char* usql =
            "UPDATE chat_folders SET title=?2, icon_name=?3, sort_index=?4, include_contacts=?5, include_non_contacts=?6, "
            "include_groups=?7, include_channels=?8, include_bots=?9, exclude_muted=?10, exclude_read=?11, exclude_archived=?12 "
            "WHERE folder_id=?1;";
        if (sqlite3_prepare_v2(db_, usql, -1, upd.addr(), nullptr) != SQLITE_OK) return false;
        sqlite3_bind_int64(upd.get(), 1, f.folder_id);
        bindText(upd.get(), 2, f.title);
        bindText(upd.get(), 3, f.icon_name);
        sqlite3_bind_int(upd.get(), 4, f.sort_index);
        sqlite3_bind_int(upd.get(), 5, f.include_contacts ? 1 : 0);
        sqlite3_bind_int(upd.get(), 6, f.include_non_contacts ? 1 : 0);
        sqlite3_bind_int(upd.get(), 7, f.include_groups ? 1 : 0);
        sqlite3_bind_int(upd.get(), 8, f.include_channels ? 1 : 0);
        sqlite3_bind_int(upd.get(), 9, f.include_bots ? 1 : 0);
        sqlite3_bind_int(upd.get(), 10, f.exclude_muted ? 1 : 0);
        sqlite3_bind_int(upd.get(), 11, f.exclude_read ? 1 : 0);
        sqlite3_bind_int(upd.get(), 12, f.exclude_archived ? 1 : 0);
        if (sqlite3_step(upd.get()) != SQLITE_DONE) return false;
        if (sqlite3_changes(db_) > 0) return true;
    }
    StmtGuard st;
    const char* sql =
        "INSERT INTO chat_folders(folder_id, title, icon_name, sort_index, include_contacts, include_non_contacts, "
        "include_groups, include_channels, include_bots, exclude_muted, exclude_read, exclude_archived) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12);";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.get(), 1, f.folder_id);
    bindText(st.get(), 2, f.title);
    bindText(st.get(), 3, f.icon_name);
    sqlite3_bind_int(st.get(), 4, f.sort_index);
    sqlite3_bind_int(st.get(), 5, f.include_contacts ? 1 : 0);
    sqlite3_bind_int(st.get(), 6, f.include_non_contacts ? 1 : 0);
    sqlite3_bind_int(st.get(), 7, f.include_groups ? 1 : 0);
    sqlite3_bind_int(st.get(), 8, f.include_channels ? 1 : 0);
    sqlite3_bind_int(st.get(), 9, f.include_bots ? 1 : 0);
    sqlite3_bind_int(st.get(), 10, f.exclude_muted ? 1 : 0);
    sqlite3_bind_int(st.get(), 11, f.exclude_read ? 1 : 0);
    sqlite3_bind_int(st.get(), 12, f.exclude_archived ? 1 : 0);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::setFolderChats(std::int64_t folder_id, const std::vector<std::int64_t>& chat_ids) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    if (!execSqlLocked("BEGIN IMMEDIATE;")) return false;
    bool ok = true;
    {
        StmtGuard del;
        if (sqlite3_prepare_v2(db_, "DELETE FROM chat_folder_items WHERE folder_id = ?1;", -1, del.addr(), nullptr) == SQLITE_OK) {
            sqlite3_bind_int64(del.get(), 1, folder_id);
            ok = sqlite3_step(del.get()) == SQLITE_DONE;
        } else {
            ok = false;
        }
    }
    if (ok) {
        for (std::int64_t cid : chat_ids) {
            StmtGuard ins;
            if (sqlite3_prepare_v2(db_,
                    "INSERT OR IGNORE INTO chat_folder_items(folder_id, chat_id) "
                    "SELECT ?1, chat_id FROM chats WHERE chat_id = ?2;",
                    -1, ins.addr(), nullptr) != SQLITE_OK) {
                ok = false;
                break;
            }
            sqlite3_bind_int64(ins.get(), 1, folder_id);
            sqlite3_bind_int64(ins.get(), 2, cid);
            if (sqlite3_step(ins.get()) != SQLITE_DONE) {
                ok = false;
                break;
            }
        }
    }
    execSqlLocked(ok ? "COMMIT;" : "ROLLBACK;");
    return ok;
}

bool Database::addChatToFolder(std::int64_t folder_id, std::int64_t chat_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_ || folder_id <= 0 || chat_id == 0) return false;
    StmtGuard ins;
    if (sqlite3_prepare_v2(db_,
            "INSERT OR IGNORE INTO chat_folder_items(folder_id, chat_id) "
            "SELECT ?1, chat_id FROM chats WHERE chat_id = ?2;",
            -1, ins.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(ins.get(), 1, folder_id);
    sqlite3_bind_int64(ins.get(), 2, chat_id);
    return sqlite3_step(ins.get()) == SQLITE_DONE;
}

std::vector<ChatFolder> Database::listFolders() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ChatFolder> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT folder_id, title, icon_name, sort_index, include_contacts, include_non_contacts, "
            "include_groups, include_channels, include_bots, exclude_muted, exclude_read, exclude_archived "
            "FROM chat_folders ORDER BY sort_index ASC, folder_id ASC;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        ChatFolder f;
        f.folder_id = sqlite3_column_int64(st.get(), 0);
        f.title = colText(st.get(), 1);
        f.icon_name = colText(st.get(), 2);
        f.sort_index = sqlite3_column_int(st.get(), 3);
        f.include_contacts = sqlite3_column_int(st.get(), 4) != 0;
        f.include_non_contacts = sqlite3_column_int(st.get(), 5) != 0;
        f.include_groups = sqlite3_column_int(st.get(), 6) != 0;
        f.include_channels = sqlite3_column_int(st.get(), 7) != 0;
        f.include_bots = sqlite3_column_int(st.get(), 8) != 0;
        f.exclude_muted = sqlite3_column_int(st.get(), 9) != 0;
        f.exclude_read = sqlite3_column_int(st.get(), 10) != 0;
        f.exclude_archived = sqlite3_column_int(st.get(), 11) != 0;
        out.push_back(std::move(f));
    }
    return out;
}

bool Database::upsertUser(const User& u) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    const char* sql =
        "INSERT OR REPLACE INTO users(user_id, first_name, last_name, username, phone, is_contact, is_bot, avatar_local_path, status_text, updated_at) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,strftime('%s','now'));";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.get(), 1, u.user_id);
    bindText(st.get(), 2, u.first_name);
    bindText(st.get(), 3, u.last_name);
    bindText(st.get(), 4, u.username);
    bindText(st.get(), 5, u.phone);
    sqlite3_bind_int(st.get(), 6, u.is_contact ? 1 : 0);
    sqlite3_bind_int(st.get(), 7, u.is_bot ? 1 : 0);
    bindText(st.get(), 8, u.avatar_local_path);
    bindText(st.get(), 9, u.status_text);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

std::optional<User> Database::getUser(std::int64_t user_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT user_id, first_name, last_name, username, phone, is_contact, is_bot, avatar_local_path, status_text "
            "FROM users WHERE user_id = ?1;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_int64(st.get(), 1, user_id);
    if (sqlite3_step(st.get()) == SQLITE_ROW) {
        User u;
        u.user_id = sqlite3_column_int64(st.get(), 0);
        u.first_name = colText(st.get(), 1);
        u.last_name = colText(st.get(), 2);
        u.username = colText(st.get(), 3);
        u.phone = colText(st.get(), 4);
        u.is_contact = sqlite3_column_int(st.get(), 5) != 0;
        u.is_bot = sqlite3_column_int(st.get(), 6) != 0;
        u.avatar_local_path = colText(st.get(), 7);
        u.status_text = colText(st.get(), 8);
        return u;
    }
    return std::nullopt;
}

std::vector<User> Database::searchUsers(const std::string& query, int limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<User> out;
    if (!db_) return out;
    std::string pat = "%" + query + "%";
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT user_id, first_name, last_name, username, phone, is_contact, is_bot, avatar_local_path, status_text "
            "FROM users WHERE first_name LIKE ?1 OR last_name LIKE ?1 OR username LIKE ?1 OR phone LIKE ?1 "
            "ORDER BY is_contact DESC, first_name ASC LIMIT ?2;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return out;
    }
    bindText(st.get(), 1, pat);
    sqlite3_bind_int(st.get(), 2, limit);
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        User u;
        u.user_id = sqlite3_column_int64(st.get(), 0);
        u.first_name = colText(st.get(), 1);
        u.last_name = colText(st.get(), 2);
        u.username = colText(st.get(), 3);
        u.phone = colText(st.get(), 4);
        u.is_contact = sqlite3_column_int(st.get(), 5) != 0;
        u.is_bot = sqlite3_column_int(st.get(), 6) != 0;
        u.avatar_local_path = colText(st.get(), 7);
        u.status_text = colText(st.get(), 8);
        out.push_back(std::move(u));
    }
    return out;
}

bool Database::upsertChat(const Chat& c) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    auto bindChat = [&](sqlite3_stmt* s) {
        sqlite3_bind_int64(s, 1, c.chat_id);
        bindText(s, 2, c.chat_type);
        bindText(s, 3, c.title);
        bindText(s, 4, c.username);
        bindText(s, 5, c.avatar_local_path);
        sqlite3_bind_int(s, 6, c.is_pinned ? 1 : 0);
        sqlite3_bind_int(s, 7, c.is_archived ? 1 : 0);
        sqlite3_bind_int(s, 8, c.is_muted ? 1 : 0);
        sqlite3_bind_int(s, 9, c.unread_count);
        sqlite3_bind_int64(s, 10, c.last_msg_id);
        bindText(s, 11, c.last_msg_preview);
        bindText(s, 12, c.last_msg_sender);
        sqlite3_bind_int64(s, 13, c.last_msg_date);
        sqlite3_bind_int(s, 14, c.last_msg_is_out ? 1 : 0);
        bindText(s, 15, sendStateToString(c.last_msg_send_state));
        sqlite3_bind_int64(s, 16, c.read_inbox_max_id);
        sqlite3_bind_int64(s, 17, c.read_outbox_max_id);
        sqlite3_bind_int64(s, 18, c.sort_order);
        bindText(s, 19, c.draft_text);
    };
    {
        StmtGuard upd;
        const char* usql =
            "UPDATE chats SET chat_type=?2, title=?3, username=?4, avatar_local_path=?5, is_pinned=?6, is_archived=?7, "
            "is_muted=?8, unread_count=?9, last_msg_id=?10, last_msg_preview=?11, last_msg_sender=?12, "
            "last_msg_date=?13, last_msg_is_out=?14, last_msg_send_state=?15, read_inbox_max_id=?16, "
            "read_outbox_max_id=?17, sort_order=?18, draft_text=?19, updated_at=strftime('%s','now') WHERE chat_id=?1;";
        if (sqlite3_prepare_v2(db_, usql, -1, upd.addr(), nullptr) != SQLITE_OK) return false;
        bindChat(upd.get());
        if (sqlite3_step(upd.get()) != SQLITE_DONE) return false;
        if (sqlite3_changes(db_) > 0) return true;
    }
    StmtGuard st;
    const char* sql =
        "INSERT INTO chats(chat_id, chat_type, title, username, avatar_local_path, is_pinned, is_archived, is_muted, "
        "unread_count, last_msg_id, last_msg_preview, last_msg_sender, last_msg_date, last_msg_is_out, "
        "last_msg_send_state, read_inbox_max_id, read_outbox_max_id, sort_order, draft_text, updated_at) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18,?19,strftime('%s','now'));";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return false;
    bindChat(st.get());
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

std::optional<Chat> Database::getChat(std::int64_t chat_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT chat_id, chat_type, title, username, avatar_local_path, is_pinned, is_archived, is_muted, "
            "unread_count, last_msg_id, last_msg_preview, last_msg_sender, last_msg_date, last_msg_is_out, "
            "last_msg_send_state, read_inbox_max_id, read_outbox_max_id, sort_order, draft_text "
            "FROM chats WHERE chat_id = ?1;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_int64(st.get(), 1, chat_id);
    if (sqlite3_step(st.get()) == SQLITE_ROW) {
        return readChatRow(st.get());
    }
    return std::nullopt;
}

std::vector<Chat> Database::listChats(std::int64_t folder_id, int limit, int offset) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Chat> out;
    if (!db_) return out;
    StmtGuard st;
    if (folder_id > 0) {
        const char* sql =
            "SELECT c.chat_id, c.chat_type, c.title, c.username, c.avatar_local_path, c.is_pinned, c.is_archived, c.is_muted, "
            "c.unread_count, c.last_msg_id, c.last_msg_preview, c.last_msg_sender, c.last_msg_date, c.last_msg_is_out, "
            "c.last_msg_send_state, c.read_inbox_max_id, c.read_outbox_max_id, c.sort_order, c.draft_text "
            "FROM chats c INNER JOIN chat_folder_items fi ON fi.chat_id = c.chat_id "
            "WHERE fi.folder_id = ?1 AND c.is_archived = 0 "
            "ORDER BY c.is_pinned DESC, c.sort_order DESC, c.last_msg_date DESC LIMIT ?2 OFFSET ?3;";
        if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return out;
        sqlite3_bind_int64(st.get(), 1, folder_id);
        sqlite3_bind_int(st.get(), 2, limit);
        sqlite3_bind_int(st.get(), 3, offset);
    } else {
        const char* sql =
            "SELECT chat_id, chat_type, title, username, avatar_local_path, is_pinned, is_archived, is_muted, "
            "unread_count, last_msg_id, last_msg_preview, last_msg_sender, last_msg_date, last_msg_is_out, "
            "last_msg_send_state, read_inbox_max_id, read_outbox_max_id, sort_order, draft_text "
            "FROM chats WHERE is_archived = 0 "
            "ORDER BY is_pinned DESC, sort_order DESC, last_msg_date DESC LIMIT ?1 OFFSET ?2;";
        if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return out;
        sqlite3_bind_int(st.get(), 1, limit);
        sqlite3_bind_int(st.get(), 2, offset);
    }
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        out.push_back(readChatRow(st.get()));
    }
    return out;
}

std::vector<Chat> Database::searchLocalChats(const std::string& query, int limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Chat> out;
    if (!db_) return out;
    std::string pat = "%" + query + "%";
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT chat_id, chat_type, title, username, avatar_local_path, is_pinned, is_archived, is_muted, "
            "unread_count, last_msg_id, last_msg_preview, last_msg_sender, last_msg_date, last_msg_is_out, "
            "last_msg_send_state, read_inbox_max_id, read_outbox_max_id, sort_order, draft_text "
            "FROM chats WHERE title LIKE ?1 OR username LIKE ?1 "
            "ORDER BY is_pinned DESC, sort_order DESC LIMIT ?2;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return out;
    }
    bindText(st.get(), 1, pat);
    sqlite3_bind_int(st.get(), 2, limit);
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        out.push_back(readChatRow(st.get()));
    }
    return out;
}

bool Database::setChatPinned(std::int64_t chat_id, bool pinned) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE chats SET is_pinned = ?1, updated_at = strftime('%s','now') WHERE chat_id = ?2;", -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int(st.get(), 1, pinned ? 1 : 0);
    sqlite3_bind_int64(st.get(), 2, chat_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::setChatMuted(std::int64_t chat_id, bool muted) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE chats SET is_muted = ?1, updated_at = strftime('%s','now') WHERE chat_id = ?2;", -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int(st.get(), 1, muted ? 1 : 0);
    sqlite3_bind_int64(st.get(), 2, chat_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::markChatRead(std::int64_t chat_id, std::int64_t read_inbox_max_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "UPDATE chats SET unread_count = 0, read_inbox_max_id = MAX(read_inbox_max_id, ?1), "
            "updated_at = strftime('%s','now') WHERE chat_id = ?2;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.get(), 1, read_inbox_max_id);
    sqlite3_bind_int64(st.get(), 2, chat_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::markChatUnread(std::int64_t chat_id, int unread_count) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "UPDATE chats SET unread_count = ?1, updated_at = strftime('%s','now') WHERE chat_id = ?2;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int(st.get(), 1, std::max(1, unread_count));
    sqlite3_bind_int64(st.get(), 2, chat_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

ActiveFrameSummary Database::computeActiveFrameSummary() const {
    std::lock_guard<std::mutex> lock(mutex_);
    ActiveFrameSummary sum;
    if (!db_) return sum;
    {
        StmtGuard st;
        if (sqlite3_prepare_v2(db_,
                "SELECT chat_type, SUM(unread_count) FROM chats WHERE unread_count > 0 GROUP BY chat_type;",
                -1, st.addr(), nullptr) == SQLITE_OK) {
            while (sqlite3_step(st.get()) == SQLITE_ROW) {
                std::string t = colText(st.get(), 0);
                int cnt = sqlite3_column_int(st.get(), 1);
                sum.total_unread += cnt;
                if (t == "private" || t == "secret") sum.private_unread += cnt;
                else if (t == "channel") sum.channel_unread += cnt;
                else sum.group_unread += cnt;
            }
        }
    }
    {
        StmtGuard st;
        if (sqlite3_prepare_v2(db_,
                "SELECT title, last_msg_preview FROM chats ORDER BY last_msg_date DESC, sort_order DESC LIMIT 1;",
                -1, st.addr(), nullptr) == SQLITE_OK) {
            if (sqlite3_step(st.get()) == SQLITE_ROW) {
                sum.last_chat_title = colText(st.get(), 0);
                sum.last_preview = colText(st.get(), 1);
            }
        }
    }
    return sum;
}

bool Database::upsertMessage(const Message& m) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    auto bindMsg = [&](sqlite3_stmt* s) {
        sqlite3_bind_int64(s, 1, m.chat_id);
        sqlite3_bind_int64(s, 2, m.msg_id);
        bindText(s, 3, m.client_uuid);
        sqlite3_bind_int64(s, 4, m.sender_id);
        bindText(s, 5, m.sender_name);
        sqlite3_bind_int(s, 6, m.is_outgoing ? 1 : 0);
        bindText(s, 7, contentTypeToString(m.content_type));
        bindText(s, 8, m.text_plain);
        bindText(s, 9, m.entities_json);
        sqlite3_bind_int64(s, 10, m.reply_to_msg_id);
        bindText(s, 11, m.reply_preview_text);
        bindText(s, 12, m.forward_from_name);
        sqlite3_bind_int(s, 13, m.is_edited ? 1 : 0);
        bindText(s, 14, sendStateToString(m.send_state));
        sqlite3_bind_int64(s, 15, m.media_file_id);
        bindText(s, 16, m.media_local_path);
        bindText(s, 17, m.media_thumb_path);
        bindText(s, 18, m.media_mime);
        bindText(s, 19, m.media_file_name);
        sqlite3_bind_int64(s, 20, m.media_size_bytes);
        sqlite3_bind_int(s, 21, m.media_duration_sec);
        sqlite3_bind_int(s, 22, m.media_width);
        sqlite3_bind_int(s, 23, m.media_height);
        bindText(s, 24, m.voice_waveform_json);
        bindText(s, 25, m.web_preview_url);
        bindText(s, 26, m.web_preview_title);
        bindText(s, 27, m.web_preview_desc);
        bindText(s, 28, m.web_preview_thumb);
        sqlite3_bind_int64(s, 29, m.created_at);
        sqlite3_bind_int64(s, 30, m.edited_at);
    };
    {
        StmtGuard upd;
        const char* usql =
            "UPDATE messages SET "
            "client_uuid = CASE WHEN ?3 <> '' THEN ?3 ELSE client_uuid END, "
            "sender_id=?4, "
            "sender_name = CASE WHEN ?5 <> '' THEN ?5 ELSE sender_name END, "
            "is_outgoing=?6, content_type=?7, "
            "text_plain=?8, entities_json=?9, reply_to_msg_id=?10, reply_preview_text=?11, forward_from_name=?12, "
            "is_edited=?13, send_state=?14, "
            "media_file_id = CASE WHEN ?15 > 0 THEN ?15 ELSE media_file_id END, "
            "media_local_path = CASE WHEN ?16 <> '' THEN ?16 ELSE media_local_path END, "
            "media_thumb_path = CASE WHEN ?17 <> '' THEN ?17 ELSE media_thumb_path END, "
            "media_mime=?18, media_file_name=?19, media_size_bytes=?20, media_duration_sec=?21, media_width=?22, "
            "media_height=?23, voice_waveform_json=?24, web_preview_url=?25, web_preview_title=?26, "
            "web_preview_desc=?27, web_preview_thumb=?28, edited_at=?30 WHERE chat_id=?1 AND msg_id=?2;";
        if (sqlite3_prepare_v2(db_, usql, -1, upd.addr(), nullptr) != SQLITE_OK) return false;
        bindMsg(upd.get());
        if (sqlite3_step(upd.get()) != SQLITE_DONE) return false;
        if (sqlite3_changes(db_) > 0) return true;
    }
    StmtGuard st;
    const char* sql =
        "INSERT INTO messages(chat_id, msg_id, client_uuid, sender_id, sender_name, is_outgoing, content_type, "
        "text_plain, entities_json, reply_to_msg_id, reply_preview_text, forward_from_name, is_edited, send_state, "
        "media_file_id, media_local_path, media_thumb_path, media_mime, media_file_name, media_size_bytes, "
        "media_duration_sec, media_width, media_height, voice_waveform_json, web_preview_url, web_preview_title, "
        "web_preview_desc, web_preview_thumb, created_at, edited_at) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18,?19,?20,?21,?22,?23,?24,?25,?26,?27,?28,?29,?30);";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return false;
    bindMsg(st.get());
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

std::optional<Message> Database::getMessage(std::int64_t chat_id, std::int64_t msg_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return std::nullopt;
    StmtGuard st;
    const char* sql =
        "SELECT id, chat_id, msg_id, client_uuid, sender_id, sender_name, is_outgoing, content_type, "
        "text_plain, entities_json, reply_to_msg_id, reply_preview_text, forward_from_name, is_edited, send_state, "
        "media_file_id, media_local_path, media_thumb_path, media_mime, media_file_name, media_size_bytes, "
        "media_duration_sec, media_width, media_height, voice_waveform_json, web_preview_url, web_preview_title, "
        "web_preview_desc, web_preview_thumb, created_at, edited_at "
        "FROM messages WHERE chat_id = ?1 AND msg_id = ?2;";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return std::nullopt;
    sqlite3_bind_int64(st.get(), 1, chat_id);
    sqlite3_bind_int64(st.get(), 2, msg_id);
    if (sqlite3_step(st.get()) == SQLITE_ROW) {
        return readMessageRow(st.get());
    }
    return std::nullopt;
}

std::vector<Message> Database::listMessages(std::int64_t chat_id, std::int64_t before_msg_id, int limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Message> out;
    if (!db_) return out;
    StmtGuard st;
    if (before_msg_id > 0) {
        const char* sql =
            "SELECT id, chat_id, msg_id, client_uuid, sender_id, sender_name, is_outgoing, content_type, "
            "text_plain, entities_json, reply_to_msg_id, reply_preview_text, forward_from_name, is_edited, send_state, "
            "media_file_id, media_local_path, media_thumb_path, media_mime, media_file_name, media_size_bytes, "
            "media_duration_sec, media_width, media_height, voice_waveform_json, web_preview_url, web_preview_title, "
            "web_preview_desc, web_preview_thumb, created_at, edited_at "
            "FROM messages WHERE chat_id = ?1 AND msg_id > 0 AND msg_id < ?2 ORDER BY msg_id DESC LIMIT ?3;";
        if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return out;
        sqlite3_bind_int64(st.get(), 1, chat_id);
        sqlite3_bind_int64(st.get(), 2, before_msg_id);
        sqlite3_bind_int(st.get(), 3, limit);
    } else {
        const char* sql =
            "SELECT id, chat_id, msg_id, client_uuid, sender_id, sender_name, is_outgoing, content_type, "
            "text_plain, entities_json, reply_to_msg_id, reply_preview_text, forward_from_name, is_edited, send_state, "
            "media_file_id, media_local_path, media_thumb_path, media_mime, media_file_name, media_size_bytes, "
            "media_duration_sec, media_width, media_height, voice_waveform_json, web_preview_url, web_preview_title, "
            "web_preview_desc, web_preview_thumb, created_at, edited_at "
            "FROM messages WHERE chat_id = ?1 "
            "ORDER BY (CASE WHEN msg_id <= 0 THEN 1 ELSE 0 END) DESC, "
            "(CASE WHEN msg_id > 0 THEN msg_id ELSE created_at END) DESC, msg_id ASC LIMIT ?2;";
        if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return out;
        sqlite3_bind_int64(st.get(), 1, chat_id);
        sqlite3_bind_int(st.get(), 2, limit);
    }
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        out.push_back(readMessageRow(st.get()));
    }
    std::reverse(out.begin(), out.end());
    return out;
}

std::vector<Message> Database::findMessagesByMediaFileId(std::int64_t file_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Message> out;
    if (!db_ || file_id <= 0) return out;
    StmtGuard st;
    const char* sql =
        "SELECT id, chat_id, msg_id, client_uuid, sender_id, sender_name, is_outgoing, content_type, "
        "text_plain, entities_json, reply_to_msg_id, reply_preview_text, forward_from_name, is_edited, send_state, "
        "media_file_id, media_local_path, media_thumb_path, media_mime, media_file_name, media_size_bytes, "
        "media_duration_sec, media_width, media_height, voice_waveform_json, web_preview_url, web_preview_title, "
        "web_preview_desc, web_preview_thumb, created_at, edited_at "
        "FROM messages WHERE media_file_id = ?1;";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return out;
    sqlite3_bind_int64(st.get(), 1, file_id);
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        out.push_back(readMessageRow(st.get()));
    }
    return out;
}

bool Database::updateMessageMediaPaths(std::int64_t chat_id, std::int64_t msg_id,
                                       const std::string& media_local_path, const std::string& media_thumb_path) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "UPDATE messages SET "
            "media_local_path = CASE WHEN ?1 <> '' THEN ?1 ELSE media_local_path END, "
            "media_thumb_path = CASE WHEN ?2 <> '' THEN ?2 ELSE media_thumb_path END "
            "WHERE chat_id = ?3 AND msg_id = ?4;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st.get(), 1, media_local_path);
    bindText(st.get(), 2, media_thumb_path);
    sqlite3_bind_int64(st.get(), 3, chat_id);
    sqlite3_bind_int64(st.get(), 4, msg_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::updateMessageText(std::int64_t chat_id, std::int64_t msg_id,
                                 const std::string& text_plain, const std::string& entities_json,
                                 std::int64_t edited_at) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "UPDATE messages SET text_plain = ?1, entities_json = ?2, is_edited = 1, edited_at = ?3 "
            "WHERE chat_id = ?4 AND msg_id = ?5;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st.get(), 1, text_plain);
    bindText(st.get(), 2, entities_json);
    sqlite3_bind_int64(st.get(), 3, edited_at);
    sqlite3_bind_int64(st.get(), 4, chat_id);
    sqlite3_bind_int64(st.get(), 5, msg_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::updateMessageSendState(std::int64_t chat_id, std::int64_t msg_id, SendState state) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "UPDATE messages SET send_state = ?1 WHERE chat_id = ?2 AND msg_id = ?3;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st.get(), 1, sendStateToString(state));
    sqlite3_bind_int64(st.get(), 2, chat_id);
    sqlite3_bind_int64(st.get(), 3, msg_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::reconcileLocalMessage(std::int64_t chat_id, const std::string& client_uuid,
                                     std::int64_t server_msg_id, SendState state) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    if (!execSqlLocked("BEGIN IMMEDIATE;")) return false;
    bool ok = true;
    {
        StmtGuard del;
        if (sqlite3_prepare_v2(db_,
                "DELETE FROM messages WHERE chat_id = ?1 AND msg_id = ?2 AND client_uuid <> ?3;",
                -1, del.addr(), nullptr) == SQLITE_OK) {
            sqlite3_bind_int64(del.get(), 1, chat_id);
            sqlite3_bind_int64(del.get(), 2, server_msg_id);
            bindText(del.get(), 3, client_uuid);
            ok = sqlite3_step(del.get()) == SQLITE_DONE;
        } else {
            ok = false;
        }
    }
    if (ok) {
        StmtGuard st;
        if (sqlite3_prepare_v2(db_,
                "UPDATE messages SET msg_id = ?1, send_state = ?2 WHERE chat_id = ?3 AND client_uuid = ?4;",
                -1, st.addr(), nullptr) == SQLITE_OK) {
            sqlite3_bind_int64(st.get(), 1, server_msg_id);
            bindText(st.get(), 2, sendStateToString(state));
            sqlite3_bind_int64(st.get(), 3, chat_id);
            bindText(st.get(), 4, client_uuid);
            ok = sqlite3_step(st.get()) == SQLITE_DONE;
        } else {
            ok = false;
        }
    }
    execSqlLocked(ok ? "COMMIT;" : "ROLLBACK;");
    return ok;
}

bool Database::deleteMessages(std::int64_t chat_id, const std::vector<std::int64_t>& msg_ids) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    if (!execSqlLocked("BEGIN IMMEDIATE;")) return false;
    bool ok = true;
    for (std::int64_t mid : msg_ids) {
        StmtGuard st;
        if (sqlite3_prepare_v2(db_, "DELETE FROM messages WHERE chat_id = ?1 AND msg_id = ?2;", -1, st.addr(), nullptr) != SQLITE_OK) {
            ok = false;
            break;
        }
        sqlite3_bind_int64(st.get(), 1, chat_id);
        sqlite3_bind_int64(st.get(), 2, mid);
        if (sqlite3_step(st.get()) != SQLITE_DONE) {
            ok = false;
            break;
        }
    }
    execSqlLocked(ok ? "COMMIT;" : "ROLLBACK;");
    return ok;
}

std::vector<Message> Database::searchMessagesFts(const std::string& query, std::int64_t chat_id, int limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Message> out;
    if (!db_ || query.empty()) return out;
    std::string fts_q = escapeFtsToken(query);
    StmtGuard st;
    if (chat_id != 0) {
        const char* sql =
            "SELECT m.id, m.chat_id, m.msg_id, m.client_uuid, m.sender_id, m.sender_name, m.is_outgoing, m.content_type, "
            "m.text_plain, m.entities_json, m.reply_to_msg_id, m.reply_preview_text, m.forward_from_name, m.is_edited, m.send_state, "
            "m.media_file_id, m.media_local_path, m.media_thumb_path, m.media_mime, m.media_file_name, m.media_size_bytes, "
            "m.media_duration_sec, m.media_width, m.media_height, m.voice_waveform_json, m.web_preview_url, m.web_preview_title, "
            "m.web_preview_desc, m.web_preview_thumb, m.created_at, m.edited_at "
            "FROM messages m INNER JOIN messages_fts f ON f.docid = m.id "
            "WHERE messages_fts MATCH ?1 AND m.chat_id = ?2 ORDER BY m.created_at DESC LIMIT ?3;";
        if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return out;
        bindText(st.get(), 1, fts_q);
        sqlite3_bind_int64(st.get(), 2, chat_id);
        sqlite3_bind_int(st.get(), 3, limit);
    } else {
        const char* sql =
            "SELECT m.id, m.chat_id, m.msg_id, m.client_uuid, m.sender_id, m.sender_name, m.is_outgoing, m.content_type, "
            "m.text_plain, m.entities_json, m.reply_to_msg_id, m.reply_preview_text, m.forward_from_name, m.is_edited, m.send_state, "
            "m.media_file_id, m.media_local_path, m.media_thumb_path, m.media_mime, m.media_file_name, m.media_size_bytes, "
            "m.media_duration_sec, m.media_width, m.media_height, m.voice_waveform_json, m.web_preview_url, m.web_preview_title, "
            "m.web_preview_desc, m.web_preview_thumb, m.created_at, m.edited_at "
            "FROM messages m INNER JOIN messages_fts f ON f.docid = m.id "
            "WHERE messages_fts MATCH ?1 ORDER BY m.created_at DESC LIMIT ?2;";
        if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return out;
        bindText(st.get(), 1, fts_q);
        sqlite3_bind_int(st.get(), 2, limit);
    }
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        out.push_back(readMessageRow(st.get()));
    }
    return out;
}

bool Database::enqueueOutbox(const OutboxItem& item) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    const char* sql =
        "INSERT OR REPLACE INTO outbox_queue(client_uuid, chat_id, action_type, payload_json, status, attempt_count, next_retry_at, last_error, created_at) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9);";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return false;
    bindText(st.get(), 1, item.client_uuid);
    sqlite3_bind_int64(st.get(), 2, item.chat_id);
    bindText(st.get(), 3, item.action_type);
    bindText(st.get(), 4, item.payload_json);
    bindText(st.get(), 5, item.status);
    sqlite3_bind_int(st.get(), 6, item.attempt_count);
    sqlite3_bind_int64(st.get(), 7, item.next_retry_at);
    bindText(st.get(), 8, item.last_error);
    sqlite3_bind_int64(st.get(), 9, item.created_at > 0 ? item.created_at : static_cast<std::int64_t>(std::time(nullptr)));
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

std::vector<OutboxItem> Database::listDueOutbox(std::int64_t now_sec, int limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<OutboxItem> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT queue_id, client_uuid, chat_id, action_type, payload_json, status, attempt_count, next_retry_at, last_error, created_at "
            "FROM outbox_queue WHERE status IN ('pending', 'waiting_flood') AND next_retry_at <= ?1 "
            "ORDER BY next_retry_at ASC, queue_id ASC LIMIT ?2;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_int64(st.get(), 1, now_sec);
    sqlite3_bind_int(st.get(), 2, limit);
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        OutboxItem o;
        o.queue_id = sqlite3_column_int64(st.get(), 0);
        o.client_uuid = colText(st.get(), 1);
        o.chat_id = sqlite3_column_int64(st.get(), 2);
        o.action_type = colText(st.get(), 3);
        o.payload_json = colText(st.get(), 4);
        o.status = colText(st.get(), 5);
        o.attempt_count = sqlite3_column_int(st.get(), 6);
        o.next_retry_at = sqlite3_column_int64(st.get(), 7);
        o.last_error = colText(st.get(), 8);
        o.created_at = sqlite3_column_int64(st.get(), 9);
        out.push_back(std::move(o));
    }
    return out;
}

std::vector<OutboxItem> Database::listAllPendingOutbox() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<OutboxItem> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT queue_id, client_uuid, chat_id, action_type, payload_json, status, attempt_count, next_retry_at, last_error, created_at "
            "FROM outbox_queue WHERE status != 'failed' ORDER BY queue_id ASC;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        OutboxItem o;
        o.queue_id = sqlite3_column_int64(st.get(), 0);
        o.client_uuid = colText(st.get(), 1);
        o.chat_id = sqlite3_column_int64(st.get(), 2);
        o.action_type = colText(st.get(), 3);
        o.payload_json = colText(st.get(), 4);
        o.status = colText(st.get(), 5);
        o.attempt_count = sqlite3_column_int(st.get(), 6);
        o.next_retry_at = sqlite3_column_int64(st.get(), 7);
        o.last_error = colText(st.get(), 8);
        o.created_at = sqlite3_column_int64(st.get(), 9);
        out.push_back(std::move(o));
    }
    return out;
}

bool Database::updateOutboxStatus(const std::string& client_uuid, const std::string& status,
                                  int attempt_count, std::int64_t next_retry_at, const std::string& last_error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "UPDATE outbox_queue SET status=?1, attempt_count=?2, next_retry_at=?3, last_error=?4 WHERE client_uuid=?5;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st.get(), 1, status);
    sqlite3_bind_int(st.get(), 2, attempt_count);
    sqlite3_bind_int64(st.get(), 3, next_retry_at);
    bindText(st.get(), 4, last_error);
    bindText(st.get(), 5, client_uuid);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::removeOutbox(const std::string& client_uuid) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "DELETE FROM outbox_queue WHERE client_uuid = ?1;", -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st.get(), 1, client_uuid);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

int Database::resetInFlightOutbox() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return 0;
    if (!execSqlLocked("UPDATE outbox_queue SET status = 'pending' WHERE status = 'in_flight';")) return 0;
    return sqlite3_changes(db_);
}

bool Database::upsertMediaCache(const MediaCacheEntry& e) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    const char* sql =
        "INSERT OR REPLACE INTO media_cache(cache_key, chat_id, msg_id, media_kind, local_path, size_bytes, is_pinned, last_accessed_at, created_at) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9);";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return false;
    std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
    bindText(st.get(), 1, e.cache_key);
    sqlite3_bind_int64(st.get(), 2, e.chat_id);
    sqlite3_bind_int64(st.get(), 3, e.msg_id);
    bindText(st.get(), 4, e.media_kind);
    bindText(st.get(), 5, e.local_path);
    sqlite3_bind_int64(st.get(), 6, e.size_bytes);
    sqlite3_bind_int(st.get(), 7, e.is_pinned ? 1 : 0);
    sqlite3_bind_int64(st.get(), 8, e.last_accessed_at > 0 ? e.last_accessed_at : now);
    sqlite3_bind_int64(st.get(), 9, e.created_at > 0 ? e.created_at : now);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

std::optional<MediaCacheEntry> Database::getMediaCache(const std::string& cache_key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT cache_key, chat_id, msg_id, media_kind, local_path, size_bytes, is_pinned, last_accessed_at, created_at "
            "FROM media_cache WHERE cache_key = ?1;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    bindText(st.get(), 1, cache_key);
    if (sqlite3_step(st.get()) == SQLITE_ROW) {
        MediaCacheEntry e;
        e.cache_key = colText(st.get(), 0);
        e.chat_id = sqlite3_column_int64(st.get(), 1);
        e.msg_id = sqlite3_column_int64(st.get(), 2);
        e.media_kind = colText(st.get(), 3);
        e.local_path = colText(st.get(), 4);
        e.size_bytes = sqlite3_column_int64(st.get(), 5);
        e.is_pinned = sqlite3_column_int(st.get(), 6) != 0;
        e.last_accessed_at = sqlite3_column_int64(st.get(), 7);
        e.created_at = sqlite3_column_int64(st.get(), 8);
        return e;
    }
    return std::nullopt;
}

bool Database::touchMediaCache(const std::string& cache_key, std::int64_t now_sec) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "UPDATE media_cache SET last_accessed_at = ?1 WHERE cache_key = ?2;", -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.get(), 1, now_sec);
    bindText(st.get(), 2, cache_key);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

std::int64_t Database::totalMediaCacheBytes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return 0;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "SELECT COALESCE(SUM(size_bytes), 0) FROM media_cache;", -1, st.addr(), nullptr) != SQLITE_OK) {
        return 0;
    }
    if (sqlite3_step(st.get()) == SQLITE_ROW) {
        return sqlite3_column_int64(st.get(), 0);
    }
    return 0;
}

std::vector<MediaCacheEntry> Database::listLruEvictionCandidates(int limit) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<MediaCacheEntry> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT cache_key, chat_id, msg_id, media_kind, local_path, size_bytes, is_pinned, last_accessed_at, created_at "
            "FROM media_cache WHERE is_pinned = 0 ORDER BY last_accessed_at ASC LIMIT ?1;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_int(st.get(), 1, limit);
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        MediaCacheEntry e;
        e.cache_key = colText(st.get(), 0);
        e.chat_id = sqlite3_column_int64(st.get(), 1);
        e.msg_id = sqlite3_column_int64(st.get(), 2);
        e.media_kind = colText(st.get(), 3);
        e.local_path = colText(st.get(), 4);
        e.size_bytes = sqlite3_column_int64(st.get(), 5);
        e.is_pinned = sqlite3_column_int(st.get(), 6) != 0;
        e.last_accessed_at = sqlite3_column_int64(st.get(), 7);
        e.created_at = sqlite3_column_int64(st.get(), 8);
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<MediaCacheEntry> Database::listAllMediaCache(bool include_pinned) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<MediaCacheEntry> out;
    if (!db_) return out;
    StmtGuard st;
    const char* sql = include_pinned
        ? "SELECT cache_key, chat_id, msg_id, media_kind, local_path, size_bytes, is_pinned, last_accessed_at, created_at FROM media_cache;"
        : "SELECT cache_key, chat_id, msg_id, media_kind, local_path, size_bytes, is_pinned, last_accessed_at, created_at FROM media_cache WHERE is_pinned = 0;";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return out;
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        MediaCacheEntry e;
        e.cache_key = colText(st.get(), 0);
        e.chat_id = sqlite3_column_int64(st.get(), 1);
        e.msg_id = sqlite3_column_int64(st.get(), 2);
        e.media_kind = colText(st.get(), 3);
        e.local_path = colText(st.get(), 4);
        e.size_bytes = sqlite3_column_int64(st.get(), 5);
        e.is_pinned = sqlite3_column_int(st.get(), 6) != 0;
        e.last_accessed_at = sqlite3_column_int64(st.get(), 7);
        e.created_at = sqlite3_column_int64(st.get(), 8);
        out.push_back(std::move(e));
    }
    return out;
}

bool Database::removeMediaCacheEntry(const std::string& cache_key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_, "DELETE FROM media_cache WHERE cache_key = ?1;", -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    bindText(st.get(), 1, cache_key);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::upsertHubSync(const HubSyncEntry& e) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    const char* sql =
        "INSERT OR REPLACE INTO hub_sync_state(chat_id, hub_source_id, hub_sync_id, last_msg_id, unread_count, is_present_in_hub, updated_at) "
        "VALUES(?1,?2,?3,?4,?5,?6,strftime('%s','now'));";
    if (sqlite3_prepare_v2(db_, sql, -1, st.addr(), nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st.get(), 1, e.chat_id);
    bindText(st.get(), 2, e.hub_source_id);
    bindText(st.get(), 3, e.hub_sync_id);
    sqlite3_bind_int64(st.get(), 4, e.last_msg_id);
    sqlite3_bind_int(st.get(), 5, e.unread_count);
    sqlite3_bind_int(st.get(), 6, e.is_present_in_hub ? 1 : 0);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

std::optional<HubSyncEntry> Database::getHubSyncByChat(std::int64_t chat_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT chat_id, hub_source_id, hub_sync_id, last_msg_id, unread_count, is_present_in_hub, updated_at "
            "FROM hub_sync_state WHERE chat_id = ?1;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_int64(st.get(), 1, chat_id);
    if (sqlite3_step(st.get()) == SQLITE_ROW) {
        HubSyncEntry e;
        e.chat_id = sqlite3_column_int64(st.get(), 0);
        e.hub_source_id = colText(st.get(), 1);
        e.hub_sync_id = colText(st.get(), 2);
        e.last_msg_id = sqlite3_column_int64(st.get(), 3);
        e.unread_count = sqlite3_column_int(st.get(), 4);
        e.is_present_in_hub = sqlite3_column_int(st.get(), 5) != 0;
        e.updated_at = sqlite3_column_int64(st.get(), 6);
        return e;
    }
    return std::nullopt;
}

std::optional<HubSyncEntry> Database::getHubSyncBySource(const std::string& hub_source_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return std::nullopt;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT chat_id, hub_source_id, hub_sync_id, last_msg_id, unread_count, is_present_in_hub, updated_at "
            "FROM hub_sync_state WHERE hub_source_id = ?1;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    bindText(st.get(), 1, hub_source_id);
    if (sqlite3_step(st.get()) == SQLITE_ROW) {
        HubSyncEntry e;
        e.chat_id = sqlite3_column_int64(st.get(), 0);
        e.hub_source_id = colText(st.get(), 1);
        e.hub_sync_id = colText(st.get(), 2);
        e.last_msg_id = sqlite3_column_int64(st.get(), 3);
        e.unread_count = sqlite3_column_int(st.get(), 4);
        e.is_present_in_hub = sqlite3_column_int(st.get(), 5) != 0;
        e.updated_at = sqlite3_column_int64(st.get(), 6);
        return e;
    }
    return std::nullopt;
}

std::vector<HubSyncEntry> Database::listHubSyncEntries() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<HubSyncEntry> out;
    if (!db_) return out;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "SELECT chat_id, hub_source_id, hub_sync_id, last_msg_id, unread_count, is_present_in_hub, updated_at "
            "FROM hub_sync_state WHERE is_present_in_hub = 1;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(st.get()) == SQLITE_ROW) {
        HubSyncEntry e;
        e.chat_id = sqlite3_column_int64(st.get(), 0);
        e.hub_source_id = colText(st.get(), 1);
        e.hub_sync_id = colText(st.get(), 2);
        e.last_msg_id = sqlite3_column_int64(st.get(), 3);
        e.unread_count = sqlite3_column_int(st.get(), 4);
        e.is_present_in_hub = sqlite3_column_int(st.get(), 5) != 0;
        e.updated_at = sqlite3_column_int64(st.get(), 6);
        out.push_back(std::move(e));
    }
    return out;
}

bool Database::markHubSyncRemoved(std::int64_t chat_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    StmtGuard st;
    if (sqlite3_prepare_v2(db_,
            "UPDATE hub_sync_state SET is_present_in_hub = 0, updated_at = strftime('%s','now') WHERE chat_id = ?1;",
            -1, st.addr(), nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int64(st.get(), 1, chat_id);
    return sqlite3_step(st.get()) == SQLITE_DONE;
}

bool Database::wipeSessionData() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!db_) return false;
    return execSqlLocked(
        "BEGIN IMMEDIATE;"
        "DELETE FROM hub_sync_state;"
        "DELETE FROM outbox_queue;"
        "DELETE FROM media_cache;"
        "DELETE FROM messages;"
        "DELETE FROM chat_folder_items;"
        "DELETE FROM chat_folders;"
        "DELETE FROM chats;"
        "DELETE FROM users;"
        "COMMIT;");
}

} // namespace estagigram::core
