/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Json.hpp"

#include <functional>
#include <memory>
#include <string>

namespace estagigram::engine {

struct BackendConfig {
    int api_id{0};
    std::string api_hash{};
    bool use_test_dc{false};
    std::string data_dir{};
    std::string files_dir{};
};

class ITelegramBackend {
public:
    using UpdateCallback = std::function<void(const core::Json& update)>;

    virtual ~ITelegramBackend() = default;

    virtual bool start(const BackendConfig& cfg, UpdateCallback on_update) = 0;
    virtual void stop() = 0;
    virtual void send(const core::Json& td_request) = 0;
    virtual void setNetworkType(const std::string& net_type) = 0; // "wifi" | "cellular" | "offline"
};

std::unique_ptr<ITelegramBackend> createMockTelegramBackend();

#ifdef ESTAGIGRAM_ENABLE_TDLIB
std::unique_ptr<ITelegramBackend> createTdlibBackend();
#endif

} // namespace estagigram::engine
