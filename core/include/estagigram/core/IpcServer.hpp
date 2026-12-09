/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "estagigram/core/Json.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace estagigram::core {

class IpcServer {
public:
    // Callback recebe (client_fd, method, params) e retorna resposta Json (ou objeto {"error": ...})
    using CommandHandler = std::function<Json(int client_id, const std::string& method, const Json& params)>;

    IpcServer() = default;
    ~IpcServer();

    IpcServer(const IpcServer&) = delete;
    IpcServer& operator=(const IpcServer&) = delete;

    bool start(const std::string& token, CommandHandler handler, int requested_port = 0);
    void stop();

    int port() const { return port_; }
    bool isRunning() const { return running_.load(); }
    int authenticatedClientCount() const;

    void broadcastEvent(const std::string& event_name, const Json& payload);
    bool sendResponseToClient(int client_id, const Json& response_envelope);

private:
    struct ClientConn {
        int fd{-1};
        bool authenticated{false};
        std::string role{};
        std::int64_t connected_at_ms{0};
        std::string recv_buf{};
    };

    int listen_fd_{-1};
    int port_{0};
    std::string expected_token_{};
    CommandHandler handler_{};
    std::atomic<bool> running_{false};
    std::thread accept_thread_{};

    mutable std::mutex clients_mutex_{};
    std::map<int, ClientConn> clients_{};

    void loop();
    void handleReadable(int fd);
    void handleClientJson(ClientConn& conn, const std::string& text);
    void removeClientLocked(int fd);
};

} // namespace estagigram::core
