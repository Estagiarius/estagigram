/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Json.hpp"

#include <optional>
#include <string>
#include <vector>

namespace estagigram::core {

class IpcClientSync {
public:
    IpcClientSync() = default;
    ~IpcClientSync();

    bool connectAndAuth(const std::string& host, int port, const std::string& token, const std::string& role = "test");
    void disconnect();
    bool isConnected() const { return fd_ >= 0; }

    std::optional<Json> call(const std::string& method, const Json& params = Json::object(), int timeout_ms = 3000);
    std::optional<Json> readNextEvent(int timeout_ms = 500);
    const std::vector<Json>& queuedEvents() const { return events_; }
    void clearEvents() { events_.clear(); }

private:
    int fd_{-1};
    int next_id_{1};
    std::vector<Json> events_{};
};

} // namespace estagigram::core
