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

namespace estagigram::core {

struct CacheStats {
    std::int64_t total_bytes{0};
    std::int64_t limit_bytes{0};
    int file_count{0};
    std::string download_base_dir{};
};

class CacheManager {
public:
    explicit CacheManager(Database& db);

    std::string downloadBaseDir() const;
    bool setDownloadBaseDir(const std::string& dir);

    std::int64_t cacheLimitMb() const;
    bool setCacheLimitMb(std::int64_t limit_mb);

    bool registerFile(const MediaCacheEntry& entry);
    bool touchFile(const std::string& cache_key, std::int64_t now_sec = 0);

    // Remove arquivos menos recentemente acessados (is_pinned = 0) ate <= 85% do limite
    int evictLruIfNeeded();

    // Limpeza manual (por padrao preserva arquivos fixados)
    int clearCache(bool include_pinned = false);

    CacheStats stats() const;

private:
    Database& db_;
};

} // namespace estagigram::core
