/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "estagigram/core/CacheManager.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>

namespace estagigram::core {

CacheManager::CacheManager(Database& db) : db_(db) {}

std::string CacheManager::downloadBaseDir() const {
    return db_.getSettingOr("download_base_dir", "/accounts/1000/shared/downloads/Estagigram");
}

bool CacheManager::setDownloadBaseDir(const std::string& dir) {
    if (dir.empty()) return false;
    return db_.setSetting("download_base_dir", dir);
}

std::int64_t CacheManager::cacheLimitMb() const {
    std::string v = db_.getSettingOr("cache_limit_mb", "256");
    std::int64_t mb = std::atoll(v.c_str());
    return std::max<std::int64_t>(32, mb);
}

bool CacheManager::setCacheLimitMb(std::int64_t limit_mb) {
    std::int64_t clamped = std::clamp<std::int64_t>(limit_mb, 32, 8192);
    return db_.setSetting("cache_limit_mb", std::to_string(clamped));
}

bool CacheManager::registerFile(const MediaCacheEntry& entry) {
    bool ok = db_.upsertMediaCache(entry);
    if (ok) {
        evictLruIfNeeded();
    }
    return ok;
}

bool CacheManager::touchFile(const std::string& cache_key, std::int64_t now_sec) {
    std::int64_t ts = now_sec > 0 ? now_sec : static_cast<std::int64_t>(std::time(nullptr));
    return db_.touchMediaCache(cache_key, ts);
}

int CacheManager::evictLruIfNeeded() {
    std::int64_t limit_bytes = cacheLimitMb() * 1024LL * 1024LL;
    std::int64_t current = db_.totalMediaCacheBytes();
    if (current <= limit_bytes) return 0;

    std::int64_t target = (limit_bytes * 85) / 100;
    int removed = 0;

    while (current > target) {
        auto candidates = db_.listLruEvictionCandidates(64);
        if (candidates.empty()) break;
        for (const auto& c : candidates) {
            if (current <= target) break;
            std::error_code ec;
            if (!c.local_path.empty()) {
                std::filesystem::remove(c.local_path, ec);
            }
            if (db_.removeMediaCacheEntry(c.cache_key)) {
                current -= c.size_bytes;
                ++removed;
            }
        }
    }
    return removed;
}

int CacheManager::clearCache(bool include_pinned) {
    auto entries = db_.listAllMediaCache(include_pinned);
    int removed = 0;
    for (const auto& e : entries) {
        std::error_code ec;
        if (!e.local_path.empty()) {
            std::filesystem::remove(e.local_path, ec);
        }
        if (db_.removeMediaCacheEntry(e.cache_key)) {
            ++removed;
        }
    }
    return removed;
}

CacheStats CacheManager::stats() const {
    CacheStats st;
    st.total_bytes = db_.totalMediaCacheBytes();
    st.limit_bytes = cacheLimitMb() * 1024LL * 1024LL;
    st.file_count = static_cast<int>(db_.listAllMediaCache(true).size());
    st.download_base_dir = downloadBaseDir();
    return st;
}

} // namespace estagigram::core
