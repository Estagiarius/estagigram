/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/RetryPolicy.hpp"

#include <algorithm>

namespace estagigram::core {

std::int64_t RetryPolicy::computeBackoffMs(int attempt, std::uint64_t seed) {
    int clamped = std::clamp(attempt, 0, 10);
    std::int64_t delay = kBaseDelayMs << clamped;
    if (delay > kMaxDelayMs) delay = kMaxDelayMs;
    // Jitter deterministico de 0% a 25% usando LCG simples
    std::uint64_t mixed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    std::int64_t jitter_pct = static_cast<std::int64_t>((mixed >> 32) % 26ULL);
    std::int64_t jitter = (delay * jitter_pct) / 100;
    return std::min(kMaxDelayMs, delay + jitter);
}

std::int64_t RetryPolicy::nextRetryTimestampSec(std::int64_t now_sec, int attempt, std::uint64_t seed) {
    std::int64_t ms = computeBackoffMs(attempt, seed);
    std::int64_t sec = std::max<std::int64_t>(1, (ms + 999) / 1000);
    return now_sec + sec;
}

std::int64_t RetryPolicy::scheduleFloodWaitSec(std::int64_t now_sec, int retry_after_sec) {
    int wait = std::max(1, retry_after_sec);
    return now_sec + static_cast<std::int64_t>(wait);
}

} // namespace estagigram::core
