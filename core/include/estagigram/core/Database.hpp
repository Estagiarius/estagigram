/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Types.hpp"

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

namespace estagigram::core {

class Database {
public:
    Database() = default;
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool open(const std::string& path, std::string* error = nullptr);
    void close();
    bool isOpen() const { return db_ != nullptr; }

    // Settings
    std::optional<std::string> getSetting(const std::string& key) const;
    std::string getSettingOr(const std::string& key, const std::string& def) const;
    bool setSetting(const std::string& key, const std::string& value);

    // Proxies
    bool upsertProxy(const ProxyConfig& proxy);
    std::vector<ProxyConfig> listProxies() const;
    bool enableProxy(std::int64_t proxy_id);
    bool disableAllProxies();

    // Folders
    bool upsertFolder(const ChatFolder& folder);
    bool setFolderChats(std::int64_t folder_id, const std::vector<std::int64_t>& chat_ids);
    bool addChatToFolder(std::int64_t folder_id, std::int64_t chat_id);
    std::vector<ChatFolder> listFolders() const;

    // Users
    bool upsertUser(const User& user);
    std::optional<User> getUser(std::int64_t user_id) const;
    std::vector<User> searchUsers(const std::string& query, int limit = 30) const;

    // Chats
    bool upsertChat(const Chat& chat);
    std::optional<Chat> getChat(std::int64_t chat_id) const;
    std::vector<Chat> listChats(std::int64_t folder_id = 0, int limit = 50, int offset = 0) const;
    std::vector<Chat> searchLocalChats(const std::string& query, int limit = 30) const;
    bool setChatPinned(std::int64_t chat_id, bool pinned);
    bool setChatMuted(std::int64_t chat_id, bool muted);
    bool markChatRead(std::int64_t chat_id, std::int64_t read_inbox_max_id);
    bool markChatUnread(std::int64_t chat_id, int unread_count);
    ActiveFrameSummary computeActiveFrameSummary() const;

    // Messages & FTS4
    bool upsertMessage(const Message& msg);
    std::optional<Message> getMessage(std::int64_t chat_id, std::int64_t msg_id) const;
    std::vector<Message> listMessages(std::int64_t chat_id, std::int64_t before_msg_id = 0, int limit = 50) const;
    std::vector<Message> findMessagesByMediaFileId(std::int64_t file_id) const;
    bool updateMessageMediaPaths(std::int64_t chat_id, std::int64_t msg_id,
                                 const std::string& media_local_path, const std::string& media_thumb_path);
    bool updateMessageText(std::int64_t chat_id, std::int64_t msg_id,
                           const std::string& text_plain, const std::string& entities_json,
                           std::int64_t edited_at);
    bool updateMessageSendState(std::int64_t chat_id, std::int64_t msg_id, SendState state);
    bool reconcileLocalMessage(std::int64_t chat_id, const std::string& client_uuid,
                               std::int64_t server_msg_id, SendState state);
    bool deleteMessages(std::int64_t chat_id, const std::vector<std::int64_t>& msg_ids);
    std::vector<Message> searchMessagesFts(const std::string& query, std::int64_t chat_id = 0, int limit = 50) const;

    // Outbox queue
    bool enqueueOutbox(const OutboxItem& item);
    std::vector<OutboxItem> listDueOutbox(std::int64_t now_sec, int limit = 50) const;
    std::vector<OutboxItem> listAllPendingOutbox() const;
    bool updateOutboxStatus(const std::string& client_uuid, const std::string& status,
                            int attempt_count, std::int64_t next_retry_at, const std::string& last_error);
    bool removeOutbox(const std::string& client_uuid);
    int resetInFlightOutbox();

    // Media cache LRU
    bool upsertMediaCache(const MediaCacheEntry& entry);
    std::optional<MediaCacheEntry> getMediaCache(const std::string& cache_key) const;
    bool touchMediaCache(const std::string& cache_key, std::int64_t now_sec);
    std::int64_t totalMediaCacheBytes() const;
    std::vector<MediaCacheEntry> listLruEvictionCandidates(int limit = 100) const;
    std::vector<MediaCacheEntry> listAllMediaCache(bool include_pinned) const;
    bool removeMediaCacheEntry(const std::string& cache_key);

    // Hub sync state
    bool upsertHubSync(const HubSyncEntry& entry);
    std::optional<HubSyncEntry> getHubSyncByChat(std::int64_t chat_id) const;
    std::optional<HubSyncEntry> getHubSyncBySource(const std::string& hub_source_id) const;
    std::vector<HubSyncEntry> listHubSyncEntries() const;
    bool markHubSyncRemoved(std::int64_t chat_id);

    // Logout cleanup
    bool wipeSessionData();

private:
    sqlite3* db_{nullptr};
    mutable std::mutex mutex_{};

    bool execSqlLocked(const std::string& sql, std::string* error = nullptr);
};

} // namespace estagigram::core
