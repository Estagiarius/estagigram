/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <cstdint>

namespace estagigram::core {

class RetryPolicy {
public:
    static constexpr std::int64_t kBaseDelayMs = 1000;
    static constexpr std::int64_t kMaxDelayMs = 60000;

    // Calcula atraso exponencial com jitter deterministico de 0..25%
    static std::int64_t computeBackoffMs(int attempt, std::uint64_t seed);

    // Calcula proximo timestamp (em segundos) para erros normais de rede
    static std::int64_t nextRetryTimestampSec(std::int64_t now_sec, int attempt, std::uint64_t seed);

    // Respeita estritamente FLOOD_WAIT_X retornado pelo servidor Telegram
    static std::int64_t scheduleFloodWaitSec(std::int64_t now_sec, int retry_after_sec);
};

} // namespace estagigram::core
