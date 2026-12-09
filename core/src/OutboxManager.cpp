/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/OutboxManager.hpp"
#include "estagigram/core/RetryPolicy.hpp"

#include <functional>

namespace estagigram::core {

OutboxManager::OutboxManager(Database& db) : db_(db) {}

int OutboxManager::recoverInFlight() {
    return db_.resetInFlightOutbox();
}

bool OutboxManager::enqueue(const OutboxItem& item) {
    OutboxItem copy = item;
    if (copy.status.empty()) copy.status = "pending";
    return db_.enqueueOutbox(copy);
}

std::vector<OutboxItem> OutboxManager::dueItems(std::int64_t now_sec, int limit) {
    auto items = db_.listDueOutbox(now_sec, limit);
    for (auto& it : items) {
        db_.updateOutboxStatus(it.client_uuid, "in_flight", it.attempt_count, it.next_retry_at, it.last_error);
        it.status = "in_flight";
    }
    return items;
}

bool OutboxManager::markAttemptFailed(const OutboxItem& item, std::int64_t now_sec, const std::string& error, int max_attempts) {
    int next_attempt = item.attempt_count + 1;
    if (next_attempt >= max_attempts) {
        return db_.updateOutboxStatus(item.client_uuid, "failed", next_attempt, 0, error);
    }
    std::uint64_t seed = static_cast<std::uint64_t>(std::hash<std::string>{}(item.client_uuid)) ^ static_cast<std::uint64_t>(next_attempt);
    std::int64_t next_ts = RetryPolicy::nextRetryTimestampSec(now_sec, next_attempt, seed);
    return db_.updateOutboxStatus(item.client_uuid, "pending", next_attempt, next_ts, error);
}

bool OutboxManager::markFloodWait(const OutboxItem& item, std::int64_t now_sec, int retry_after_sec) {
    std::int64_t next_ts = RetryPolicy::scheduleFloodWaitSec(now_sec, retry_after_sec);
    return db_.updateOutboxStatus(item.client_uuid, "waiting_flood", item.attempt_count, next_ts,
                                  "FLOOD_WAIT_" + std::to_string(retry_after_sec));
}

bool OutboxManager::markCompleted(const std::string& client_uuid) {
    return db_.removeOutbox(client_uuid);
}

} // namespace estagigram::core
