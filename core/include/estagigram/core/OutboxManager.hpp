/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Database.hpp"
#include "estagigram/core/Types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace estagigram::core {

class OutboxManager {
public:
    explicit OutboxManager(Database& db);

    int recoverInFlight();
    bool enqueue(const OutboxItem& item);
    std::vector<OutboxItem> dueItems(std::int64_t now_sec, int limit = 32);
    bool markAttemptFailed(const OutboxItem& item, std::int64_t now_sec, const std::string& error, int max_attempts = 12);
    bool markFloodWait(const OutboxItem& item, std::int64_t now_sec, int retry_after_sec);
    bool markCompleted(const std::string& client_uuid);

private:
    Database& db_;
};

} // namespace estagigram::core
